addToLibrary({
  $ObmWeb: {
    files: new Map(),
    filePath: (file) => '/web/' + file.name.replace(/[\/\\]/g, '_'),
    register(file, imported = false) {
      const dir = imported ? '/web/imports' : '/web';
      FS.mkdirTree(dir);
      const path = imported ? dir + '/' + ObmWeb.filePath(file).slice(5) : ObmWeb.filePath(file);
      try { FS.unlink(path); } catch (e) {}
      FS.writeFile(path, new Uint8Array(0));
      const node = FS.lookupPath(path).node;
      node.usedBytes = file.size;
      node.mtime = node.ctime = node.atime = file.lastModified;
      ObmWeb.files.set(path, file);
      return path;
    },
    // Keep a same-name file available for rollback until the launcher validates the pick.
    pendingGame: null,
    stageGame(file, handle) {
      const previous = ObmWeb.files.get(ObmWeb.filePath(file));
      const path = ObmWeb.register(file);
      ObmWeb.pendingGame = { path, previous, handle };
      return path;
    },
    pickWithInput: (accept, finish) => {
      const input = document.createElement('input');
      input.type = 'file';
      if (accept)
        input.accept = accept;
      input.addEventListener('change', () => finish(input.files[0]));
      input.addEventListener('cancel', () => finish(null));
      input.click();
    },
    // A picked File lasts only as long as the page. Where the browser has the
    // File System Access API, the game file's handle is kept in IndexedDB with
    // its /web path, so a reload opens the same file without picking it again.
    database: () => new Promise((resolve, reject) => {
      const request = indexedDB.open('obm-web-files', 1);
      request.onupgradeneeded = () => request.result.createObjectStore('handles');
      request.onsuccess = () => resolve(request.result);
      request.onerror = () => reject(request.error);
    }),
    storeGame: async (record) => {
      const database = await ObmWeb.database();
      try {
        await new Promise((resolve, reject) => {
          const transaction = database.transaction('handles', 'readwrite');
          transaction.objectStore('handles').put(record, 'game');
          transaction.oncomplete = resolve;
          transaction.onerror = () => reject(transaction.error);
        });
      } finally {
        database.close();
      }
    },
    loadGame: async () => {
      const database = await ObmWeb.database();
      try {
        return await new Promise((resolve, reject) => {
          const request = database.transaction('handles').objectStore('handles').get('game');
          request.onsuccess = () => resolve(request.result);
          request.onerror = () => reject(request.error);
        });
      } finally {
        database.close();
      }
    },
    // A browser asks again for read access after a reload, and grants it
    // only from a click: offer one over the page.
    askAccess: (handle) => new Promise((resolve) => {
      const panel = document.createElement('div');
      panel.style.cssText = 'position:fixed;inset:0;z-index:10;display:flex;flex-direction:column;align-items:center;' +
        'justify-content:center;gap:16px;background:#000;color:#ddd;font:14px system-ui,sans-serif';
      const text = document.createElement('div');
      text.textContent = 'Open Blood Money needs access to ' + handle.name + ' again.';
      const buttons = document.createElement('div');
      buttons.style.cssText = 'display:flex;gap:12px';
      const allow = document.createElement('button');
      allow.textContent = 'Open ' + handle.name;
      const skip = document.createElement('button');
      skip.textContent = 'Not now';
      const done = (state) => {
        panel.remove();
        resolve(state);
      };
      allow.addEventListener('click', () => handle.requestPermission({ mode: 'read' }).then(done, () => done('denied')));
      skip.addEventListener('click', () => done('denied'));
      buttons.append(allow, skip);
      panel.append(text, buttons);
      document.body.append(panel);
      allow.focus();
    })
  },

  obm_web_pick_game__deps: ['$ObmWeb', '$FS', '$stringToNewUTF8', 'free', 'ObmWebPickDone'],
  obm_web_pick_game: () => {
    let settled = false;
    const finish = (path) => {
      if (settled)
        return;
      settled = true;
      const pointer = path ? stringToNewUTF8(path) : 0;
      _ObmWebPickDone(pointer);
      if (pointer)
        _free(pointer);
    };
    if (!window.showOpenFilePicker || !window.indexedDB) {
      ObmWeb.pickWithInput('.zip,.iso', (file) => finish(file ? ObmWeb.stageGame(file, null) : ''));
      return;
    }
    window.showOpenFilePicker({ types: [{
      description: 'PC ZIP or Xbox 360 ISO',
      accept: { 'application/zip': ['.zip'], 'application/x-iso9660-image': ['.iso'] }
    }] })
      .then(async ([handle]) => finish(ObmWeb.stageGame(await handle.getFile(), handle)))
      .catch((error) => {
        if (error.name !== 'AbortError')
          console.error('choosing the game file failed', error);
        finish('');
      });
  },

  obm_web_finish_game_pick__deps: ['$ObmWeb', '$FS'],
  obm_web_finish_game_pick: (saved) => {
    if (!ObmWeb.pendingGame)
      return;
    const { path, previous, handle } = ObmWeb.pendingGame;
    ObmWeb.pendingGame = null;
    if (!saved) {
      if (previous)
        ObmWeb.register(previous);
      else {
        ObmWeb.files.delete(path);
        FS.unlink(path);
      }
    } else if (handle) {
      ObmWeb.storeGame({ path, handle }).catch((error) => console.error('keeping the game file failed', error));
    }
  },

  obm_web_pick_file__deps: ['$ObmWeb', '$FS', '$stringToNewUTF8', '$UTF8ToString', 'free', 'ObmWebPickDone'],
  obm_web_pick_file: (accept) => {
    let settled = false;
    ObmWeb.pickWithInput(UTF8ToString(accept), (file) => {
      if (settled)
        return;
      settled = true;
      const pointer = file ? stringToNewUTF8(ObmWeb.register(file, true)) : 0;
      _ObmWebPickDone(pointer);
      if (pointer)
        _free(pointer);
    });
  },

  // Reopens the game file kept from an earlier visit when the settings still
  // name it (its /web path); 1 when it is open again.
  obm_web_restore_game__async: true,
  obm_web_restore_game__deps: ['$ObmWeb', '$FS', '$UTF8ToString'],
  obm_web_restore_game: async (path) => {
    try {
      if (!window.showOpenFilePicker || !window.indexedDB)
        return 0;
      const record = await ObmWeb.loadGame();
      if (!record || record.path !== UTF8ToString(path))
        return 0;
      let state = await record.handle.queryPermission({ mode: 'read' });
      if (state === 'prompt')
        state = await ObmWeb.askAccess(record.handle);
      if (state !== 'granted')
        return 0;
      return ObmWeb.register(await record.handle.getFile()) === record.path ? 1 : 0;
    } catch (error) {
      console.error('reopening the game file failed', error);
      return 0;
    }
  },

  obm_web_file_known__deps: ['$ObmWeb', '$UTF8ToString'],
  obm_web_file_known: (path) => ObmWeb.files.has(UTF8ToString(path)) ? 1 : 0,

  obm_web_file_size__deps: ['$ObmWeb', '$UTF8ToString'],
  obm_web_file_size: (path) => {
    const file = ObmWeb.files.get(UTF8ToString(path));
    return file ? file.size : -1;
  },

  obm_web_file_read__async: true,
  obm_web_file_read__deps: ['$ObmWeb', '$UTF8ToString'],
  obm_web_file_read: async (path, offset, size, destination) => {
    const file = ObmWeb.files.get(UTF8ToString(path));
    if (!file)
      return -1;
    try {
      const bytes = new Uint8Array(await file.slice(offset, offset + size).arrayBuffer());
      HEAPU8.set(bytes, destination >>> 0);
      return bytes.length;
    } catch (error) {
      // The file may have moved or been modified since the user picked it.
      return -1;
    }
  }
});
