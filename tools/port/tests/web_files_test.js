// Run the Emscripten library with in-memory stand-ins for the browser and MEMFS.
const assert = require('assert').strict;
let library;
global.addToLibrary = (value) => { library = value; };
require('../../../port/web/library.js');
global.ObmWeb = library.$ObmWeb;
const nodes = new Map();
global.FS = {
  mkdirTree() {},
  unlink(path) { nodes.delete(path); },
  writeFile(path, bytes) {
    assert.equal(bytes.length, 0);
    nodes.set(path, {});
  },
  lookupPath: (path) => ({ node: nodes.get(path) })
};
global.HEAPU8 = new Uint8Array(16);
global.UTF8ToString = global.stringToNewUTF8 = (text) => text;
global._free = () => {};
global.window = {};

async function test() {
  let input;
  global.document = {
    createElement() {
      input = { addEventListener(event, fn) { this[event] = fn; }, click() {} };
      return input;
    }
  };
  const picks = [];
  global._ObmWebPickDone = (path) => picks.push(path);
  library.obm_web_pick_game();
  assert.equal(input.accept, '.zip,.iso');
  input.cancel();
  assert.deepEqual(picks, [0]);
  library.obm_web_pick_game();
  const zip = { name: 'PC.zip', size: 12, lastModified: 1 };
  input.files = [zip];
  input.change();
  assert.equal(picks.pop(), '/web/PC.zip');
  library.obm_web_finish_game_pick(1);
  assert.equal(ObmWeb.files.get('/web/PC.zip'), zip);

  library.obm_web_pick_file('.zip');
  const imported = { name: 'PC.zip', size: 77, lastModified: 2 };
  input.files = [imported];
  input.change();
  assert.equal(picks.pop(), '/web/imports/PC.zip');
  assert.equal(ObmWeb.files.get('/web/PC.zip'), zip);
  assert.equal(nodes.get('/web/PC.zip').usedBytes, zip.size);

  const offset = 2 ** 32 + 123;
  const iso = {
    name: 'Game.ISO', size: 7 * 2 ** 30, lastModified: 2,
    slice(start, end) {
      assert.equal(start, offset);
      assert.equal(end, offset + 2);
      return { arrayBuffer: async () => Uint8Array.of(42, 43).buffer };
    }
  };
  const path = '/web/Game.ISO';
  const handle = { getFile: async () => iso, queryPermission: async () => 'granted' };
  let record;
  ObmWeb.storeGame = async (value) => { record = value; };
  ObmWeb.loadGame = async () => record;
  window.indexedDB = {};
  const pick = (fileHandle) => new Promise((resolve) => {
    window.showOpenFilePicker = async ({ types }) => {
      assert.deepEqual(Object.values(types[0].accept).flat(), ['.zip', '.iso']);
      return [fileHandle];
    };
    global._ObmWebPickDone = resolve;
    library.obm_web_pick_game();
  });
  assert.equal(await pick(handle), path);
  assert.equal(record, undefined);
  library.obm_web_finish_game_pick(1);
  assert.equal(record.handle, handle);
  ObmWeb.files.clear();
  assert.equal(await library.obm_web_restore_game('/web/Other.iso'), 0);
  assert.equal(await library.obm_web_restore_game(path), 1);
  assert.equal(library.obm_web_file_size(path), iso.size);
  assert.equal(await library.obm_web_file_read(path, offset, 2, 4), 2);
  assert.deepEqual(HEAPU8.slice(4, 6), Uint8Array.of(42, 43));

  // A failed replacement with an identical filename must preserve both the
  // previous open File and the handle saved for a subsequent visit.
  const broken = { ...iso, size: 9, slice() { throw new Error('file moved'); } };
  assert.equal(await pick({ getFile: async () => broken }), path);
  assert.equal(await library.obm_web_file_read(path, 0, 2, 0), -1);
  library.obm_web_finish_game_pick(0);
  assert.equal(ObmWeb.files.get(path), iso);
  assert.equal(nodes.get(path).usedBytes, iso.size);
  assert.equal(record.handle, handle);
}

test().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
