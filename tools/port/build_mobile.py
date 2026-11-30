#!/usr/bin/env python3
"""Build an unsigned Open Blood Money IPA or APK using the pinned port dependencies."""
import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

from app_icons import ICONS, install_apple_icon
from package_release import licences
from setup_port import (
    PORT_TOOLS, ROOT, build_ffmpeg, build_tools, ffmpeg_source, install_imgui, install_lua,
    load_port_config, sdl_source, zlib_source,
)

NDK_VERSION = "28.2.13676358"
ANDROID_API = 30
IOS_VERSION = "16.0"
BUILD = ROOT / "build/port/mobile"


def ios_flags():
    sdk = subprocess.check_output(["xcrun", "--sdk", "iphoneos", "--show-sdk-path"], text=True).strip()
    target = f"-target arm64-apple-ios{IOS_VERSION}"
    return [
        "-DCMAKE_SYSTEM_NAME=iOS", "-DCMAKE_OSX_SYSROOT=iphoneos",
        "-DCMAKE_OSX_ARCHITECTURES=arm64", f"-DCMAKE_OSX_DEPLOYMENT_TARGET={IOS_VERSION}",
    ], [
        "--target-os=darwin", "--arch=arm64", "--cc=xcrun --sdk iphoneos clang",
        f"--sysroot={sdk}", f"--extra-cflags={target}", f"--extra-ldflags={target}",
    ], "ios"


def android_flags(ndk):
    sdk_root = os.environ.get("ANDROID_HOME") or os.environ.get("ANDROID_SDK_ROOT")
    if not ndk and not sdk_root:
        raise SystemExit("Set ANDROID_HOME or pass --ndk with the Android NDK directory")
    ndk = Path(ndk).resolve() if ndk else Path(sdk_root) / "ndk" / NDK_VERSION
    toolchain = ndk / "build/cmake/android.toolchain.cmake"
    if not toolchain.is_file():
        raise SystemExit(f"Android NDK missing at {ndk}")
    tools, = (ndk / "toolchains/llvm/prebuilt").glob("*/bin")
    version = next(line.split("=", 1)[1].strip() for line in (ndk / "source.properties").read_text().splitlines()
                   if line.startswith("Pkg.Revision"))
    return [
        f"-DCMAKE_TOOLCHAIN_FILE={toolchain}", "-DANDROID_ABI=arm64-v8a",
        f"-DANDROID_PLATFORM=android-{ANDROID_API}", "-DANDROID_STL=c++_static",
    ], [
        "--target-os=android", "--arch=aarch64", f"--cc={tools}/aarch64-linux-android{ANDROID_API}-clang",
        f"--ar={tools}/llvm-ar", f"--nm={tools}/llvm-nm", f"--ranlib={tools}/llvm-ranlib",
    ], f"android-{version}"


def write_licences(destination, target):
    config = load_port_config()
    if not (PORT_TOOLS / "src" / f"ffmpeg-{config['ffmpeg']['version']}" / "COPYING.LGPLv2.1").is_file():
        ffmpeg_source(config)
    destination.mkdir(parents=True, exist_ok=True)
    for name, text in licences(config, target).items():
        (destination / name).write_text(text)


def package_ios(build, destination):
    with tempfile.TemporaryDirectory(prefix="ipa-", dir=build) as temporary:
        payload = Path(temporary) / "Payload"
        app = payload / "OpenBloodMoney.app"
        shutil.copytree(build / app.name, app)
        install_apple_icon(app / "Info.plist", app, "iphoneos", IOS_VERSION)
        write_licences(app / "licences", "ios")
        subprocess.run(["ditto", "-c", "-k", "--norsrc", "--keepParent", str(payload), str(destination)], check=True)


def parse_version_numbers(version):
    match = re.match(r"^v?(\d+)(?:\.(\d+))?(?:\.(\d+))?(?:\.(\d+))?(?:[-+].*)?$", version.strip())
    if not match:
        return None
    return tuple(int(part) if part is not None else 0 for part in match.groups())


def android_version(version):
    cleaned = re.sub(r"^v(?=\d)", "", version.strip()) or "dev"
    numbers = parse_version_numbers(version)
    if not numbers:
        return cleaned, 1
    code = max(1, numbers[0] * 10000 + numbers[1] * 100 + numbers[2])
    return cleaned, code


def package_android(build, sdl, destination, ndk_version, version):
    project = build / "apk"
    main = project / "src/main"
    sdl_project = sdl / "android-project"
    sdl_main = sdl_project / "app/src/main"
    mobile = ROOT / "port/mobile/android"
    if main.exists():
        shutil.rmtree(main)
    main.mkdir(parents=True)
    for path in ("settings.gradle", "build.gradle"):
        shutil.copyfile(mobile / path, project / path)
    shutil.copyfile(mobile / "AndroidManifest.xml", main / "AndroidManifest.xml")
    shutil.copytree(mobile / "res", main / "res")
    drawables = main / "res/drawable-nodpi"
    drawables.mkdir()
    for asset in ("background", "foreground", "monochrome"):
        name = f"openbloodmoney_{asset}.png"
        shutil.copyfile(ICONS / "android" / name, drawables / name)
    shutil.copytree(sdl_main / "java", main / "java")
    activity = main / "java/org/openbloodmoney/openbloodmoney"
    activity.mkdir(parents=True)
    shutil.copyfile(mobile / "OpenBloodActivity.java", activity / "OpenBloodActivity.java")
    shutil.copytree(ROOT / "port/builtin_mods", main / "assets/builtin_mods")
    write_licences(main / "assets/licences", "android")
    libraries = main / "jniLibs/arm64-v8a"
    libraries.mkdir(parents=True)
    shutil.copyfile(build / "libopenbloodmoney.so", libraries / "libopenbloodmoney.so")
    shutil.copyfile(build / "sdl/libSDL3.so", libraries / "libSDL3.so")

    shutil.copytree(sdl_project / "gradle", project / "gradle", dirs_exist_ok=True)
    shutil.copy2(sdl_project / "gradlew", project / "gradlew")
    wrapper = project / "gradle/wrapper/gradle-wrapper.properties"
    wrapper.write_text(wrapper.read_text().replace("gradle-8.12-bin.zip", "gradle-8.13-bin.zip"))
    version_name, version_code = android_version(version)
    subprocess.run([
        str(project / "gradlew"), "--no-daemon", f"-PopenbloodmoneyNdk={ndk_version}",
        f"-PopenbloodmoneyVersionName={version_name}", f"-PopenbloodmoneyVersionCode={version_code}",
        "assembleRelease",
    ], cwd=project, check=True)
    apk, = (project / "build/outputs/apk/release").glob("*-unsigned.apk")
    shutil.copyfile(apk, destination)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("platform", choices=("ios", "android"))
    parser.add_argument("--version", default=None)
    parser.add_argument("--ndk", help="Override the Android NDK directory")
    parser.add_argument("--build-only", action="store_true", help="Compile the native target and skip packaging")
    args = parser.parse_args()

    config = load_port_config()
    raw_version = args.version or config["version"]
    cmake, ninja = build_tools(config)
    sdl = sdl_source(config)
    zlib_source(config)
    install_imgui(config)
    install_lua(config)
    ios = args.platform == "ios"
    cmake_flags, ffmpeg_flags, target = ios_flags() if ios else android_flags(args.ndk)
    prefix = PORT_TOOLS / "mobile" / target / f"ffmpeg-{config['ffmpeg']['version']}"
    build_ffmpeg(config, prefix, prefix.parent / "ffmpeg-build", ["--enable-cross-compile", "--enable-pic", *ffmpeg_flags])

    build = BUILD / target
    subprocess.run([
        cmake, "-S", str(ROOT / "port"), "-B", str(build), "-G", "Ninja",
        f"-DCMAKE_MAKE_PROGRAM={ninja}", "-DCMAKE_BUILD_TYPE=Release", f"-DOB_SDL_SOURCE={sdl}",
        "-DOB_REQUIRE_FFMPEG=ON", f"-DOB_FFMPEG_ROOT={prefix}", f"-DOB_VERSION={raw_version}", *cmake_flags,
    ], check=True)
    subprocess.run([cmake, "--build", str(build), "--target", "openbloodmoney"], check=True)
    if args.build_only:
        return

    output = ROOT / "build/release"
    output.mkdir(parents=True, exist_ok=True)
    extension = "ipa" if ios else "apk"
    version = re.sub(r"[^A-Za-z0-9._-]", "-", raw_version)
    destination = output / f"openbloodmoney-{version}-{args.platform}-arm64-unsigned.{extension}"
    if ios:
        package_ios(build, destination)
    else:
        package_android(build, sdl, destination, target.removeprefix("android-"), raw_version)
    print(destination)


if __name__ == "__main__":
    main()
