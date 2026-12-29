// Prints which commit the app is built from, and which commits surely have the same firmware code:
// all those since anything the firmware is made of was touched.
// The firmware inside the app is named after its content instead (see desktop-app.yml), because
// many changes in core/ are for the app only and leave the firmware as it was.
// Needs the whole git history.
const { execFileSync } = require('child_process');
const path = require('path');

const root = path.join(__dirname, '../../..');
const PARTS = ['core', 'synth', 'util', 'platforms/imx', 'version.mk', 'Makefile'];
const git = (...args) => execFileSync('git', ['-C', root, ...args], { encoding: 'utf8' }).split('\n')
  .filter(Boolean).map((commit) => commit.slice(0, 7));

const [app] = git('rev-parse', 'HEAD');
const [touched] = git('log', '-1', '--first-parent', '--format=%H', '--', ...PARTS);
const same = [...git('rev-list', '--first-parent', `${touched}..HEAD`), touched];


// Firmware installed before it was named after its content: same content, named after commits
// (the content name is the one from GitHub's compiler, which differs from other builds)
const EARLIER = { '5026da3': ['1b9edb2', 'f0ad1d2', '8bb324e', 'bf35c3f', '78f93be', '23f96d5'] };

console.log(JSON.stringify({ app, same, earlier: EARLIER }));
