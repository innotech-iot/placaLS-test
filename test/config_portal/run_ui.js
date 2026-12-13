#!/usr/bin/env node
'use strict';
// Execute the embedded page's actual JavaScript with a small DOM/fetch harness.
const fs = require('node:fs');
const vm = require('node:vm');
const assert = require('node:assert/strict');
const path = require('node:path');
const html = fs.readFileSync(path.join(__dirname, '../../html/config.html'), 'utf8');
const nodes = new Map();
class Element {
    constructor(){ this.events = {}; this.checked = false; this.disabled = false; this.hidden = false; this.dataset = {}; this.type = 'text'; this._value = ''; }
    set value(value){ this._value = String(value); }
    get value(){ return this._value; }
    set innerHTML(value){ parse(value); }
    append(){}
    insertAdjacentHTML(position, value){ parse(value); }
    setAttribute(key, value){ this[key] = value; }
    addEventListener(name, fn){ this.events[name] = fn; }
    reportValidity(){ return true; }
}
function parse(markup){
    for(const match of markup.matchAll(/<[^>]+\bid="([^"]+)"[^>]*>/g)){
        const node = new Element();
        node.id = match[1];
        node.type = /\btype="([^"]+)"/.exec(match[0])?.[1] || 'text';
        node.disabled = /\sdisabled[\s>]/.test(match[0]);
        node.hidden = /\shidden[\s>]/.test(match[0]);
        nodes.set(node.id, node);
    }
}
parse(html.split('<script>')[0]);
const fixture = {
    id: 'laundryctrl-14C19F4429B4', token: '77'.repeat(16),
    wifi: Array.from({length: 4}, (_, i) => ({enabled: i === 0, ssid: i === 0 ? 'Lavanderia' : '', pswd: i === 0 ? 'senha-atual' : ''})),
    current: {washing: {operating: 123, idle: 45}, dryer: {operating: 678, idle: 90}},
    timers: [1000, 2000, 3000, 4000, 5000, 6000, 7000]
};
let failLoad = false, failSave = false;
const posts = [];
const context = vm.createContext({
    document: {getElementById: id => nodes.get(id), createElement: () => new Element()},
    TextEncoder, AbortController, setTimeout, clearTimeout, console,
    fetch: async (url, options) => {
        if(!options.method){
            if(failLoad) throw new Error('Falha na conexão');
            return {ok: true, json: async () => JSON.parse(JSON.stringify(fixture))};
        }
        posts.push({url, options, payload: JSON.parse(options.body)});
        return {ok: !failSave, json: async () => ({result: failSave ? 0 : 1, message: failSave ? 'Falha ao salvar.' : 'A placa será reiniciada.'})};
    }
});
vm.runInContext(html.split('<script>')[1].split('</script>')[0], context);
const settle = () => new Promise(resolve => setImmediate(resolve));
const run = code => vm.runInContext(code, context);
(async () => {
    await settle();
    assert.equal(run('loaded'), true);
    assert.equal(nodes.get('ssid-0').value, 'Lavanderia');
    assert.equal(nodes.get('pswd-0').value, 'senha-atual');
    assert.equal(nodes.get('dryer-operating').value, '678');
    assert.equal(nodes.get('timer-6').value, '7000');
    assert.equal(nodes.get('ssid-1').disabled, true);
    nodes.get('reveal-0').events.click();
    assert.equal(nodes.get('pswd-0').type, 'text');
    nodes.get('reveal-0').events.click();
    assert.equal(nodes.get('pswd-0').type, 'password');

    nodes.get('timer-2').value = '4321';
    await nodes.get('config-form').events.submit({preventDefault(){}});
    assert.equal(posts.length, 1);
    assert.equal(posts[0].url, '/api/config');
    assert.equal(posts[0].options.headers['X-Config-Token'], fixture.token);
    assert.equal(posts[0].payload.timers[2], 4321);
    assert.deepEqual(Object.keys(posts[0].payload).sort(), ['current', 'timers', 'wifi']);
    assert.equal(nodes.get('save').disabled, true);

    run('setWorking(false)');
    nodes.get('timer-2').value = '-1';
    await nodes.get('config-form').events.submit({preventDefault(){}});
    assert.equal(posts.length, 1);
    assert.equal(nodes.get('status').dataset.kind, 'error');
    nodes.get('timer-2').value = '4321';
    failSave = true;
    await nodes.get('config-form').events.submit({preventDefault(){}});
    assert.equal(nodes.get('save').disabled, false);
    assert.equal(nodes.get('status').textContent, 'Falha ao salvar.');
    failSave = false;

    await nodes.get('exit').events.click();
    assert.equal(posts.at(-1).url, '/api/restart');
    assert.deepEqual(posts.at(-1).payload, {});
    failLoad = true; await run('load()');
    assert.equal(nodes.get('retry').hidden, false);
    assert.equal(nodes.get('settings').disabled, true);
    failLoad = false; await run('load()');
    assert.equal(nodes.get('settings').disabled, false);
    assert.equal(nodes.get('ssid-0').value, 'Lavanderia');
    console.log('PASS: actual page JS loads current values, toggles passwords/networks, sends only requested settings with session token, handles validation/save/load failures and exits without saving');
})().catch(error => { console.error(error); process.exitCode = 1; });
