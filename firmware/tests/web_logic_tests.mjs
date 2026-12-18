// Tests JavaScript calculations and render paths without a browser or layout engine.
import vm from 'node:vm';
import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';

export async function run() {
  const source=await readFile(new URL('../web/app.js',import.meta.url),'utf8');
  let checks=0;
  const elements=new Map();
  const element=key=>{if(!elements.has(key))elements.set(key,{innerHTML:'',textContent:'',dataset:{},value:'',focus(){},addEventListener(){}});return elements.get(key);};
  const context=vm.createContext({
    document:{querySelector:element,addEventListener(){}},window:{addEventListener(){}},
    Intl,Date,URLSearchParams,TextEncoder,Uint32Array,performance:{now:()=>0},
    setInterval(){},setTimeout,clearTimeout,AbortController,
    fetch:async()=>{throw new Error('Unexpected request in pure logic test');},
  });
  // Only prevent automatic page load; declarations, handlers and rendering are real.
  vm.runInContext(source.replace('load();setInterval(poll,2000);',''),context);
  const evaluate=s=>vm.runInContext(s,context);
  const check=(value,label)=>{checks++;assert.ok(value,label);};
  check(evaluate("esc('<img onerror=\"x\">')")==='&lt;img onerror=&quot;x&quot;&gt;','HTML escape');
  evaluate("manualTime('2026-11-15T09:00:00')");
  check(evaluate('clockEpoch()')===Date.parse('2026-11-15T08:00:00Z'),'winter UTC');
  evaluate("manualTime('2026-07-15T09:00:00')");
  check(evaluate('clockEpoch()')===Date.parse('2026-07-15T07:00:00Z'),'summer UTC');
  for(const value of ['','2026-03-29T02:30:00','2026-10-25T02:30:00','2026-02-30T12:00:00','2038-01-01T12:00:00']) {
    assert.throws(()=>evaluate(`manualTime(${JSON.stringify(value)})`));checks++;
  }
  evaluate("manualTime('2026-11-15T09:00:00')");
  check(evaluate("nextStarts({enabled:true,repeat:'every2',anchor:'2027-04-01',time:'06:00'})").join(',')==='2027-04-01T06:00,2027-04-03T06:00,2027-04-05T06:00','far future anchor');
  check(evaluate("nextStarts({enabled:true,repeat:'weekdays',days:1,time:'06:00'})")[0]==='2026-11-16T06:00','Monday');
  evaluate("clockError='invalid input'");
  await assert.rejects(evaluate('showPreview()'),/invalid input/);checks++;
  evaluate("clockError='';draft=Array.from({length:6},emptyTask);draft[0]={...draft[0],enabled:true,name:'<script>alert(1)</script>',status:'open',next:[]};remote={tasks:draft,revision:'abcd',localTime:'2026-11-15T09:00:00'};preview={state:remote,changedRows:[],clearedRows:[],requiresRestart:false};mode='simulator';");
  for(const page of ['welcome','templates','tasks','clock','preview','saved','offline','training','finished','expired']) {
    evaluate(`page=${JSON.stringify(page)};render()`);
    const html=element('#app').innerHTML;
    check(html.includes('<h1>')&&!html.includes('<script>'),'render '+page);
  }
  evaluate("page='offline';networkState={configured:false,pending:true,scanning:false,state:'connecting',ssid:'<img src=x>',savedSsid:'',error:'<script>x</script>',lastSyncUtc:0,networks:[{ssid:'<img src=x>',rssi:-42,open:false,supported:true}]};render();updateNetwork();");
  check(!element('#network-status').innerHTML.includes('<img')&&!element('#network-status').innerHTML.includes('<script>'),'network escaping');
  check(element('#wifi-connect').disabled&&element('#wifi-scan').disabled,'pending controls');
  check(element('#wifi-next').textContent==='Versuch abbrechen & weiter','pending cancel label');
  evaluate("networkState.pending=false;networkState.configured=true;networkState.state='connected';networkState.lastSyncUtc=1794729600;updateNetwork();");
  check(!element('#wifi-connect').disabled&&!element('#wifi-forget').hidden,'connected controls');
  check(element('#wifi-next').textContent==='WLAN beibehalten & weiter','preserve configured network');
  check(element('#network-status').innerHTML.includes('automatisch abgeglichen'),'time status');
  evaluate("networkClockConflict=true;updateNetwork();");
  check(element('#network-status').innerHTML.includes('nicht automatisch gelöscht'),'backward time warning');
  evaluate("mode='device';render();");
  check(element('#app').innerHTML.includes('WPA2 schützt')&&element('#app').innerHTML.includes('HTTP ohne TLS')&&!element('#app').innerHTML.includes('flipdo-demo'),'device provisioning disclosure');
  return `${checks} JavaScript logic/render checks passed (no browser layout test)`;
}
