// The Versions panel (menu Tracker > Versions): what the app and the Tracker+ run, whether they
// belong together, and putting the app's firmware on the Tracker+. Shares window.js's names.
let versions = null;
let cardTimer = null;

// true, false, or null when no Tracker+ was seen yet
function firmwareMatches(version) {
  if (!versions || !version) return null;
  return versions.same.some((commit) => version.startsWith(commit));
}

function showVersions() {
  if (!versions) return;
  const now = connection.version, last = now || localStorage.getItem('trackerFirmware');
  const matches = connection.error === 'version' ? false : firmwareMatches(last);
  $('appVersion').textContent = versions.app;
  $('includedVersion').textContent = versions.firmware;
  const name = matches && last !== versions.firmware ? `${last}, the same as ${versions.firmware}` : last;
  $('trackerVersion').textContent = now ? name : last ? `${name} (last time it was connected)` : 'not connected yet';
  $('versionState').textContent = matches === null ? 'Connect the Tracker+ in Desktop Mode to compare.'
    : matches ? 'They match. Nothing to update.'
      : connection.error === 'version' ? 'The Tracker+ needs the firmware in this app before they can work together.'
        : 'The Tracker+ has different firmware. Put the firmware in this app on it, so that they match.';
  $('versionState').className = `state ${matches === null ? '' : matches ? 'on' : 'off'}`;
  $('update').hidden = !versions.file;
  $('noFirmware').hidden = !!versions.file;
}

async function lookForCard() {
  clearTimeout(cardTimer);
  if ($('versions').hidden || $('steps').hidden) return;
  const cards = await ipcRenderer.invoke('find-cards');
  if ($('cards').dataset.found !== cards.join('/')) {
    $('cards').dataset.found = cards.join('/');
    $('cards').replaceChildren(...cards.map((card) => {
      const button = document.createElement('button');
      button.textContent = `Copy to ${card}`;
      button.onclick = () => copyTo(card);
      return button;
    }));
    if (!cards.length) $('cards').textContent = 'Waiting for the SD card…';
  }
  cardTimer = setTimeout(lookForCard, 1000);
}

async function copyTo(card) {
  clearTimeout(cardTimer);
  $('cards').textContent = 'Copying…';
  $('cards').dataset.found = 'done';
  try {
    const ejected = await ipcRenderer.invoke('copy-firmware', card);
    $('cards').textContent = ejected ? 'Copied, and the card is ejected.'
      : 'Copied. Eject the card in the Finder before you go on.';
  } catch (e) {
    $('cards').textContent = `Not copied. ${e.message.replace(/^Error invoking.*?Error: /, '')}`;
    cardTimer = setTimeout(lookForCard, 4000);
  }
}

function openVersions() {
  engine.postMessage({ type: 'release' });
  $('steps').hidden = true;
  $('versions').hidden = false;
  showVersions();
}

function closeVersions() {
  $('versions').hidden = true;
  clearTimeout(cardTimer);
}

$('update').onclick = () => {
  $('steps').hidden = false;
  $('cards').dataset.found = '-';
  $('firmwareFile').textContent = versions.file;
  lookForCard();
};
$('latest').onclick = () => ipcRenderer.send('open-builds');
$('closeVersions').onclick = closeVersions;
$('connection').onclick = openVersions;
window.addEventListener('keydown', (e) => { if (e.code === 'Escape') closeVersions(); });

ipcRenderer.invoke('versions').then((v) => { versions = v; showConnection(); });
