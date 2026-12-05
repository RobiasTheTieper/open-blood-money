#!/usr/bin/env python3
import argparse
import difflib
import json
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from port_units import ROOT, load_port_config
from setup_port import dxc_prefix, spirv_cross_prefix

STAGES = (('vertex', 'vs_6_0'), ('fragment', 'ps_6_0'))
COUNTS = ('samplers', 'storage_textures', 'storage_buffers', 'uniform_buffers')


def compile_stage(dxc, source, entry, profile, output):
    command = [str(dxc), '-spirv', '-T', profile, '-E', entry, '-fspv-target-env=vulkan1.1',
               '-O3', '-Fo', str(output), str(source)]
    result = subprocess.run(command, capture_output=True, text=True)
    if result.returncode != 0:
        sys.exit(f'dxc failed for {source} {entry}:\n{result.stderr}')
    return output.read_bytes()


def compile_dxil(dxc, source, entry, profile, output):
    # Direct3D 12: the same HLSL, whose registers follow SDL GPU's spaces (the
    # vertex stage's textures and samplers in space0 and uniforms in space1, the
    # fragment stage's in space2 and space3). dxc validates and signs it with
    # the libdxil beside it.
    command = [str(dxc), '-T', profile, '-E', entry, '-O3', '-Fo', str(output), str(source)]
    result = subprocess.run(command, capture_output=True, text=True)
    if result.returncode != 0:
        sys.exit(f'dxc (DXIL) failed for {source} {entry}:\n{result.stderr}')
    return output.read_bytes()


def validate_uniform_bindings(spirv_cross, spirv_path, stage, uniform_buffers):
    reflection = subprocess.run([str(spirv_cross), str(spirv_path), '--reflect'],
                                capture_output=True, text=True)
    if reflection.returncode != 0:
        sys.exit(f'spirv-cross reflection failed for {spirv_path}:\n{reflection.stderr}')
    # SDL GPU assigns distinct Vulkan descriptor sets to vertex and fragment
    # uniform buffers. Metal flattens each stage's bindings into buffer slots.
    expected_set = 1 if stage == 'vertex' else 3
    for buffer in json.loads(reflection.stdout).get('ubos', []):
        binding = buffer['binding']
        if buffer['set'] != expected_set or binding >= uniform_buffers:
            sys.exit(f"{spirv_path.name}: {buffer['name']} uses uniform set {buffer['set']}, binding {binding}; "
                     f"SDL GPU expects set {expected_set} with {uniform_buffers} declared uniform buffer(s)")


def convert_msl(spirv_cross, spirv_path, output):
    command = [str(spirv_cross), str(spirv_path), '--msl', '--msl-version', '20100', '--msl-decoration-binding',
               '--output', str(output)]
    result = subprocess.run(command, capture_output=True, text=True)
    if result.returncode != 0:
        sys.exit(f'spirv-cross failed for {spirv_path}:\n{result.stderr}')
    return output.read_text()


def string_rows(text):
    for line in text.splitlines():
        escaped = line.replace('\\', '\\\\').replace('"', '\\"')
        yield f'    "{escaped}\\n"'


def byte_rows(data):
    for start in range(0, len(data), 16):
        yield '    ' + ', '.join(str(value) for value in data[start:start + 16]) + ','


def stage_counts(shader, stage):
    counts = shader.get(stage, {})
    return [str(counts.get(name, 0)) for name in COUNTS]


def generate_shaders(dxc, spirv_cross, manifest, work):
    shaders = json.loads(manifest.read_text())
    work.mkdir(parents=True, exist_ok=True)
    lines = ['#include "engine/drawing/old/_sdl/shaderssdl.h"', '']
    records = []
    for shader in shaders:
        source = manifest.parent / shader['source']
        names = []
        for stage, profile in STAGES:
            entry = shader[stage]['entry']
            name = f"{shader['name']}_{stage}"
            spirv_path = work / f'{name}.spv'
            data = compile_stage(dxc, source, entry, profile, spirv_path)
            validate_uniform_bindings(spirv_cross, spirv_path, stage, shader[stage].get('uniform_buffers', 0))
            msl = convert_msl(spirv_cross, spirv_path, work / f'{name}.metal')
            dxil = compile_dxil(dxc, source, entry, profile, work / f'{name}.dxil')
            lines.append(f'static const uint8 {name}[] = {{')
            lines.extend(byte_rows(data))
            lines.append('};')
            lines.append('')
            lines.append(f'static const char {name}_msl[] =')
            lines.extend(string_rows(msl))
            lines.append('    ;')
            lines.append('')
            lines.append(f'static const uint8 {name}_dxil[] = {{')
            lines.extend(byte_rows(dxil))
            lines.append('};')
            lines.append('')
            names.append(name)
        vertex, fragment = names
        records.append('    { "%s", "%s", %s, sizeof(%s), %s_msl, %s_dxil, sizeof(%s_dxil), %s, '
                       '"%s", %s, sizeof(%s), %s_msl, %s_dxil, sizeof(%s_dxil), %s },' % (
                           shader['name'], shader['vertex']['entry'], vertex, vertex, vertex, vertex, vertex,
                           ', '.join(stage_counts(shader, 'vertex')),
                           shader['fragment']['entry'], fragment, fragment, fragment, fragment, fragment,
                           ', '.join(stage_counts(shader, 'fragment'))))
    lines.append('const SShaderBlobSDL g_aShaderBlobs[] = {')
    lines.extend(records)
    lines.append('};')
    lines.append('')
    lines.append(f'const uint32 g_lNrShaderBlobs = {len(records)};')
    return '\n'.join(lines) + '\n'


def resolve_paths(arguments):
    config = load_port_config()
    dxc = arguments.dxc or (dxc_prefix(config) / 'bin/dxc')
    spirv_cross = arguments.spirv_cross or (spirv_cross_prefix(config) / 'bin/spirv-cross')
    manifest = arguments.manifest or (ROOT / 'port/shaders/shaders.json')
    output = arguments.output or (ROOT / 'port/shaders/generated/shaderssdl_generated.cpp')
    return dxc, spirv_cross, manifest, output


def check_shaders(dxc, spirv_cross, manifest, output, work):
    if not dxc.exists():
        sys.exit(f'dxc not found at {dxc}; run make port-setup')
    if not spirv_cross.exists():
        sys.exit(f'spirv-cross not found at {spirv_cross}; run make port-setup')
    if not output.exists():
        sys.exit(f'generated shader file missing: {output}')
    (ROOT / 'build').mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='check-shaders-', dir=ROOT / 'build') as scratch:
        scratch_dir = Path(scratch)
        work_dir = work or (scratch_dir / 'work')
        text = generate_shaders(dxc, spirv_cross, manifest, work_dir)
        candidate = scratch_dir / output.name
        candidate.write_text(text)
        committed = output.read_text()
        generated = candidate.read_text()
        if committed == generated:
            print(f'{output.relative_to(ROOT)} is up to date')
            return 0
        diff = list(difflib.unified_diff(
            committed.splitlines(), generated.splitlines(),
            fromfile=str(output.relative_to(ROOT)), tofile='regenerated', lineterm=''))
        added = sum(1 for line in diff if line.startswith('+') and not line.startswith('+++'))
        removed = sum(1 for line in diff if line.startswith('-') and not line.startswith('---'))
        print(f'{output.relative_to(ROOT)} is stale: -{removed}/+{added} lines ({len(committed)} vs {len(generated)} bytes)',
              file=sys.stderr)
        for line in diff[:80]:
            print(line, file=sys.stderr)
        if len(diff) > 80:
            print(f'... ({len(diff) - 80} more diff lines)', file=sys.stderr)
        return 1


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--dxc', type=Path)
    parser.add_argument('--spirv-cross', type=Path)
    parser.add_argument('--manifest', type=Path)
    parser.add_argument('--work', type=Path)
    parser.add_argument('--output', type=Path)
    parser.add_argument('--check', action='store_true')
    arguments = parser.parse_args()
    dxc, spirv_cross, manifest, output = resolve_paths(arguments)
    if arguments.check:
        return check_shaders(dxc, spirv_cross, manifest, output, arguments.work)
    work = arguments.work or (ROOT / 'build/port/cmake/shaders')
    text = generate_shaders(dxc, spirv_cross, manifest, work)
    if not output.exists() or output.read_text() != text:
        output.write_text(text)
    return 0


if __name__ == '__main__':
    sys.exit(main())
