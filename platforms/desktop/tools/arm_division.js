// On the Tracker+ a whole number divided by zero gives zero, and the Tracker code relies on it in a
// few places. WebAssembly stops the program instead. This replaces every division in the compiled
// module with a call to the functions in src/division.cpp, which divide as the Tracker+ does.
const { execFileSync } = require('child_process');
const fs = require('fs');
const path = require('path');

const file = process.argv[2];
const tools = path.join(process.env.EMSDK, 'upstream/bin');
const text = `${file}.wat`;
const features = ['simd', 'bulk-memory', 'bulk-memory-opt', 'sign-ext', 'mutable-globals', 'multivalue',
  'reference-types', 'nontrapping-float-to-int', 'call-indirect-overlong']
  .map((name) => `--enable-${name}`);

execFileSync(path.join(tools, 'wasm-dis'), [...features, file, '-o', text]);
let wat = fs.readFileSync(text, 'utf8');
const names = {};
for (const type of ['i32', 'i64']) {
  for (const operation of ['div_s', 'div_u', 'rem_s', 'rem_u']) {
    const name = `arm_${type}_${operation}`;
    const found = wat.match(new RegExp(`\\(export "${name}" \\(func (\\S+?)\\)\\)`));
    if (!found) throw new Error(`${name} is missing`);
    names[`${type}.${operation}`] = found[1];
  }
}
const own = new Set(Object.values(names));
let count = 0;
wat = wat.split(/(?=^ \(func )/m).map((part) => {
  const name = part.match(/^ \(func (\S+)/);
  if (name && own.has(name[1])) return part;
  return part.replace(/\((i32|i64)\.(div_s|div_u|rem_s|rem_u)\b/g, (_all, type, operation) => {
    count++;
    return `(call ${names[`${type}.${operation}`]}`;
  });
}).join('');
fs.writeFileSync(text, wat);
execFileSync(path.join(tools, 'wasm-opt'),
  [...features, text, '-o', file, '-O2', ...(process.argv.includes('--names') ? ['-g'] : [])]);
fs.unlinkSync(text);
console.log(`${count} divisions made safe`);
