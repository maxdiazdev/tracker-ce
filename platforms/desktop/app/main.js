const { app, BrowserWindow, Menu, dialog, ipcMain, powerSaveBlocker, session, shell } =
  require('electron');
const fs = require('fs');
const path = require('path');
const firmware = require('./firmware.js');

// The Tracker+ in Desktop Mode, as listed over USB
const isTracker = (port) => Number(port.vendorId) === 0x16d0 && Number(port.productId) === 0x1119;

app.commandLine.appendSwitch('enable-features', 'SharedArrayBuffer');
// The app needs no internet: no address can be looked up, and only its own files load
app.commandLine.appendSwitch('host-resolver-rules', 'MAP * ~NOTFOUND');
app.commandLine.appendSwitch('disable-background-networking');
app.commandLine.appendSwitch('disable-component-update');
app.commandLine.appendSwitch('autoplay-policy', 'no-user-gesture-required');

const settingsFile = () => path.join(app.getPath('userData'), 'settings.json');
// Opened in the browser, never by the app itself: new builds, each with its firmware inside
const BUILDS = 'https://github.com/maxdiazdev/tracker-ce/actions/workflows/desktop-app.yml' +
  '?query=branch%3Afeature%2Fdesktop-mode+is%3Asuccess';
let window, saved = false;

function quit() {
  saved = true;
  app.quit();
}

function readSettings() {
  try {
    return JSON.parse(fs.readFileSync(settingsFile(), 'utf8'));
  } catch {
    return {};
  }
}

// The folder that stands in for the SD card
function cardFolder() {
  const folder = process.env.TRACKER_CARD || readSettings().folder ||
    path.join(app.getPath('music'), 'Tracker Card');
  fs.mkdirSync(folder, { recursive: true });
  return folder;
}

async function chooseFolder() {
  const { canceled, filePaths } = await dialog.showOpenDialog(window, {
    title: 'Card folder',
    message: 'Choose a folder laid out like the SD card. Use a copy, not your only version.',
    defaultPath: cardFolder(),
    properties: ['openDirectory', 'createDirectory'],
  });
  if (canceled) return;
  fs.writeFileSync(settingsFile(), JSON.stringify({ ...readSettings(), folder: filePaths[0] }));
  window.webContents.send('menu', 'restart');
}

// Where the sound plays: 'tracker' (the Mac when no Tracker+ is there) or 'mac'
const soundChoice = () => (readSettings().sound === 'mac' ? 'mac' : 'tracker');

function chooseSound(sound) {
  fs.writeFileSync(settingsFile(), JSON.stringify({ ...readSettings(), sound }));
  window.webContents.send('menu', 'sound', sound);
}

function createWindow() {
  window = new BrowserWindow({
    width: 1000, height: 900, minWidth: 520, minHeight: 400,
    backgroundColor: '#161616', title: 'Tracker Desktop',
    webPreferences: {
      nodeIntegration: true, nodeIntegrationInWorker: true, contextIsolation: false,
      backgroundThrottling: false, spellcheck: false,
    },
  });
  window.loadFile('index.html');
  window.on('close', (event) => { // the Tracker saves its work first, then asks to quit
    if (saved) return;
    event.preventDefault();
    window.webContents.send('menu', 'quit');
    setTimeout(quit, 6000);
  });
  window.webContents.setWindowOpenHandler(() => ({ action: 'deny' }));
  window.webContents.on('will-navigate', (event) => event.preventDefault());
}

function createMenu() {
  const sound = (label, choice) => ({ label, id: `sound-${choice}`, type: 'radio',
    checked: soundChoice() === choice, click: () => chooseSound(choice) });
  const send = (what) => () => window.webContents.send('menu', what);
  Menu.setApplicationMenu(Menu.buildFromTemplate([
    { role: 'appMenu' },
    {
      label: 'Tracker',
      submenu: [
        { label: 'Show Card Folder', click: () => shell.openPath(cardFolder()) },
        { label: 'Choose Card Folder…', click: chooseFolder },
        { type: 'separator' },
        { label: 'Sound Output', submenu: [sound('Tracker+', 'tracker'), sound('Mac', 'mac')] },
        { type: 'separator' },
        { label: 'Versions…', click: send('versions') },
        { label: 'Copy Test Results', click: send('results') },
        { label: 'Restart Tracker', click: send('restart') },
      ],
    },
    {
      label: 'View',
      submenu: [
        { label: 'Show or Hide Buttons and Pads', accelerator: 'Cmd+B', click: send('controls') },
        // no full screen item: macOS adds its own to the menu named View
        { role: 'toggleDevTools' },
      ],
    },
    { role: 'windowMenu' },
  ]));
}

function allowTracker() {
  const s = session.defaultSession;
  s.setSpellCheckerEnabled(false); // it would download a dictionary
  s.webRequest.onBeforeRequest(({ url }, done) => done({ cancel: !/^(file|devtools|blob):/.test(url) }));
  const allowed = ['serial', 'midi', 'midiSysex', 'media', 'speaker-selection', 'fullscreen', 'clipboard-sanitized-write'];
  s.setPermissionCheckHandler((_contents, permission) => allowed.includes(permission));
  s.setPermissionRequestHandler((_contents, permission, done) =>
    done(permission !== 'media' && allowed.includes(permission))); // never the microphone
  s.setDevicePermissionHandler(({ deviceType, device }) => deviceType === 'serial' && isTracker(device));
  s.on('select-serial-port', (event, ports, _contents, done) => {
    event.preventDefault();
    const port = ports.find(isTracker);
    done(port ? port.portId : '');
  });
}

if (!app.requestSingleInstanceLock()) {
  app.quit(); // two copies would write to the same card folder
} else {
  app.on('second-instance', () => window && window.show());
  app.whenReady().then(() => {
    allowTracker();
    createMenu();
    ipcMain.handle('start', () => ({ folder: cardFolder(), version: app.getVersion(), sound: soundChoice() }));
    // Asking for a serial port needs a user action: this call counts as one
    ipcMain.handle('ask-for-port', () =>
      window.webContents.executeJavaScript('requestTrackerPort()', true));
    ipcMain.handle('versions', () => firmware.versions());
    ipcMain.handle('find-cards', () => firmware.findCards());
    ipcMain.handle('copy-firmware', (_event, card) => firmware.copyFirmware(card));
    ipcMain.on('open-builds', () => shell.openExternal(BUILDS));
    ipcMain.on('quit', quit);
    powerSaveBlocker.start('prevent-app-suspension');
    createWindow();
  });
  app.on('window-all-closed', () => app.quit());
}
