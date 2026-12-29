// Which app and which Tracker+ firmware belong together. Prints:
//   app       the commit this app is built from
//   firmware  the last commit that changed anything the firmware is made of
//   same      all commits whose firmware is the same as that one
// "node tools/version.js firmware" prints only the firmware's commit.
// Needs the whole git history: in a shallow clone every app seems to need new firmware.
const { execFileSync } = require('child_process');
const path = require('path');

const root = path.join(__dirname, '../../..');
const PARTS = ['core', 'synth', 'util', 'platforms/imx', 'version.mk', 'Makefile'];
const git = (...args) => execFileSync('git', ['-C', root, ...args], { encoding: 'utf8' }).split('\n')
  .filter(Boolean).map((commit) => commit.slice(0, 7));

const [app] = git('rev-parse', 'HEAD');
const [firmware] = git('log', '-1', '--first-parent', '--format=%H', '--', ...PARTS);
const same = [...git('rev-list', '--first-parent', `${firmware}..HEAD`), firmware];

console.log(process.argv[2] === 'firmware' ? firmware : JSON.stringify({ app, firmware, same }));
