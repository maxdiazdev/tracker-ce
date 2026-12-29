// The Tracker+ firmware that comes with this app, and copying it to the Tracker+'s SD card. The
// card is a disk on the Mac while the Tracker+ is in Config > USB > Storage. No internet involved.
const { execFile } = require('child_process');
const fs = require('fs');
const path = require('path');

const VOLUMES = process.env.TRACKER_VOLUMES || '/Volumes';
const FOLDER = path.join(__dirname, 'engine/firmware');

function versions() {
  const info = JSON.parse(fs.readFileSync(path.join(__dirname, 'engine/version.json'), 'utf8'));
  let file;
  try {
    file = fs.readdirSync(FOLDER).find((name) => /^TrackerPlus_CE_\w+\.ptf$/.test(name));
  } catch { /* built without firmware */ }
  if (!file) return { ...info, firmware: 'none', file: null };
  const firmware = file.slice('TrackerPlus_CE_'.length, -'.ptf'.length);
  return { ...info, firmware, same: [firmware, ...info.same, ...(info.earlier[firmware] || [])], file };
}

// The disks that look like a Tracker's SD card
function findCards() {
  try {
    return fs.readdirSync(VOLUMES, { withFileTypes: true }).filter((d) => d.isDirectory())
      .map((d) => d.name).filter((name) => {
        try {
          const folders = fs.readdirSync(path.join(VOLUMES, name)).map((f) => f.toLowerCase());
          return folders.includes('workspace') && ['firmware', 'projects'].some((f) => folders.includes(f));
        } catch {
          return false; // not allowed to look, or just removed
        }
      });
  } catch {
    return [];
  }
}

function eject(volume) {
  return new Promise((done) => {
    if (VOLUMES !== '/Volumes') done(true); // a test
    else execFile('/usr/sbin/diskutil', ['eject', volume], (error) => done(!error));
  });
}

// Returns whether the card was ejected too
async function copyFirmware(card) {
  if (!findCards().includes(card)) throw new Error('The SD card is not there any more.');
  const { file } = versions();
  const volume = path.join(VOLUMES, card);
  const target = path.join(volume, 'Firmware', file);
  const content = fs.readFileSync(path.join(FOLDER, file));

  // Under another name until it is complete, so the Tracker+ never offers half a file
  const partial = `${target}.part`;
  try {
    fs.mkdirSync(path.dirname(target), { recursive: true });
    fs.writeFileSync(partial, content, { flush: true });
    if (!fs.readFileSync(partial).equals(content)) throw new Error('The copy is damaged.');
    fs.renameSync(partial, target);
  } catch (error) {
    fs.rmSync(partial, { force: true });
    throw error;
  }
  return eject(volume);
}

module.exports = { versions, findCards, copyFirmware };
