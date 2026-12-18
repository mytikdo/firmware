'use strict';
const app=document.querySelector('#app'), dialog=document.querySelector('#editor');
const weekdays=['Mo','Di','Mi','Do','Fr','Sa','So'];
const labels={empty:'Leer',clockUnknown:'Uhrzeit prüfen',notDue:'Noch nicht fällig',open:'Offen',done:'Erledigt'};
let remote=null, draft=[], token='', page='welcome', dirty=false, preview=null, saved=false, restartPeriods=false;
let networkState=null, networkClockConflict=false, networkClockValid=false;
let clockMode='phone', clockError='', manualEpoch=0, manualStarted=0, saveAttempt=null, secondsLeft=600, ended=false, mode='device', busy=false, touchAt=0;
const esc=s=>String(s??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const clone=x=>JSON.parse(JSON.stringify(x));
const berlinFormat=new Intl.DateTimeFormat('sv-SE',{timeZone:'Europe/Berlin',year:'numeric',month:'2-digit',day:'2-digit',hour:'2-digit',minute:'2-digit',second:'2-digit',hourCycle:'h23'});
function berlin(epoch){return berlinFormat.format(new Date(epoch)).replace(' ','T');}
function clockEpoch(){return clockMode==='phone'?Date.now():manualEpoch+performance.now()-manualStarted;}
function today(){return berlin(clockEpoch()).slice(0,10);}
function dayPlus(day,n){const d=new Date(day+'T12:00:00Z');d.setUTCDate(d.getUTCDate()+n);return d.toISOString().slice(0,10);}
function prettyDay(s){if(!s)return '';const d=s.slice(0,10).split('-');return `${d[2]}.${d[1]}.${d[0]}`;}
function prettyStart(s){return prettyDay(s)+' · '+s.slice(11,16)+' Uhr';}
function emptyTask(){return {enabled:false,name:'',repeat:'daily',time:'06:00',days:127,anchor:today()};}
function rhythm(t){if(!t.enabled)return 'Dieser Platz bleibt leer';if(t.repeat==='every2')return `Alle 2 Tage · ab ${prettyDay(t.anchor)} · ${t.time}`;if(t.repeat==='weekdays')return weekdays.filter((_,i)=>t.days&(1<<i)).join(', ')+' · '+t.time;return 'Täglich · '+t.time;}
function nextStarts(t){
  if(!t.enabled)return [];const local=berlin(clockEpoch()), day=local.slice(0,10), result=[];
  let start=t.repeat==='every2'&&t.anchor>day?t.anchor:day;
  for(let i=0;i<24&&result.length<3;i++){
    const d=dayPlus(start,i);if(d===day&&t.time<=local.slice(11,16))continue;
    if(t.repeat==='every2'&&(Math.round((Date.parse(d+'T12:00:00Z')-Date.parse(t.anchor+'T12:00:00Z'))/86400000)%2!==0))continue;
    const wd=(new Date(d+'T12:00:00Z').getUTCDay()+6)%7;if(t.repeat==='weekdays'&&!(t.days&(1<<wd)))continue;
    result.push(d+'T'+t.time);
  }return result;
}
async function api(path,body){
  const options={cache:'no-store',headers:{}};
  if(body!==undefined){options.method='POST';options.headers={'Content-Type':'application/x-www-form-urlencoded','X-FlipDo-Token':token};options.body=typeof body==='string'?body:new URLSearchParams(body).toString();}
  const controller=new AbortController(), timeout=setTimeout(()=>controller.abort(),8000);options.signal=controller.signal;
  try {const r=await fetch('/api/'+path,options);const data=await r.json();if(!r.ok||!data.ok){const e=new Error(data.error||'Die Aktion konnte nicht bestätigt werden.');e.code=r.status;throw e;}return data;}
  catch(e){if(e.name==='AbortError'||e instanceof TypeError)throw new Error('Keine Bestätigung von TikDo. Bitte mit dem TikDo-WLAN verbunden bleiben und erneut versuchen.');throw e;}
  finally{clearTimeout(timeout);}
}
function message(text){const el=document.querySelector('#message');el.innerHTML=`${esc(text)}<button data-action="dismiss">Schließen</button>`;el.hidden=false;}
function fail(e){message(e.message);}
async function touch(){if(ended||!token||Date.now()-touchAt<30000)return;touchAt=Date.now();try{await api('touch',{});secondsLeft=600;}catch{/* The visible request or next poll reports a disconnection. */}}
function progress(){const names=['Aufgaben','Uhrzeit','Vorschau','Verbindung','Ausprobieren'];const n={templates:1,tasks:1,clock:2,preview:3,saved:3,offline:4,training:5}[page];if(!n)return '';return `<ol class="steps" aria-label="Einrichtungsschritte">${names.map((name,i)=>`<li class="${i+1===n?'current':i+1<n?'past':''}" ${i+1===n?'aria-current="step"':''}><b>${i+1}</b>${name}</li>`).join('')}</ol>`;}
function board(){const tasks=preview?.state.tasks||draft;return `<aside><div class="board"><div class="board-inner"><p class="eyebrow">Unser Alltag</p>${tasks.map(t=>`<div class="board-row"><div><strong>${esc(t.enabled?t.name:'Diese Zeile ist leer')}</strong><small>${esc(t.enabled?(labels[t.status]||rhythm(t)):'Fester Aufgabenplatz')}</small></div><span class="state-icon" aria-hidden="true">${!t.enabled?'—':t.status==='done'?'✓':'○'}</span></div>`).join('')}<div class="board-bottom">TikDo · Sechs Tasten. Dein Rhythmus.</div></div><p class="board-caption">Vorschau der sechs festen Aufgabenplätze</p></div></aside>`;}
function shell(content){return `${mode==='simulator'?'<div class="sim-banner">Rechner-Vorschau · Änderungen werden auf diesem Rechner gespeichert, nicht auf dem ESP32.</div>':''}${progress()}<div class="layout"><section class="panel">${content}</section>${board()}</div>`;}
function render(focus=true){
  let html='';
  if(page==='welcome')html=`<p class="eyebrow">Dein Alltag. Ein Tastendruck.</p><h1>${remote?.tasks.some(t=>t.enabled)?'Willkommen zurück.':'Hallo bei TikDo.'}</h1><p class="muted">Richte deine Aufgaben ein. Dein Board begleitet dich auch ohne Internet.</p><ul class="benefits"><li>Sechs feste Plätze für euren Alltag</li><li>Kein Konto, keine App</li><li>Heim-WLAN ist freiwillig</li></ul><div class="actions"><button class="primary" data-action="begin">${remote?.tasks.some(t=>t.enabled)?'Aufgaben bearbeiten':'Aufgaben einrichten'}</button></div><p class="hint">Namen und Wiederholungen kannst du später wieder ändern.</p>${remote?.tasks.some(t=>t.enabled)?'<button class="subtle-link" data-action="offline">WLAN und Zeitstatus</button>':''}<details><summary>Hilfe zur Verbindung</summary><p class="hint">Mit dem TikDo-WLAN verbunden bleiben und gegebenenfalls „Ohne Internet verwenden“ wählen. Am Gerät erreichst du diese Seite unter http://192.168.4.1.</p></details>`;
  if(page==='templates')html=`<p class="eyebrow">1 / Aufgaben</p><h1>Was passt zu euch?</h1><p class="muted">Die Vorschläge kannst du gleich ändern.</p>${[['alltag','Unser Alltag','Haushalt und Familienroutine'],['morgen','Guter Morgen','Ein entspannter Start in den Tag'],['empty','Eigene Aufgaben','Mit sechs leeren Zeilen beginnen']].map(([id,title,sub],i)=>`<label class="template"><input type="radio" name="template" value="${id}" ${!i?'checked':''}><strong>${title}</strong><small>${sub}</small></label>`).join('')}<div class="actions"><button class="quiet" data-action="tasks">Zurück</button><button class="primary" data-action="template">Vorlage übernehmen</button></div>`;
  if(page==='tasks')html=`<p class="eyebrow">1 / Aufgaben</p><h1>Eure sechs Aufgaben.</h1><p class="muted">Antippen zum Ändern. Oben auf der Liste ist oben am Board.</p><div class="rows">${draft.map((t,i)=>`<button class="task-row" data-edit="${i}" aria-label="Aufgabe ${i+1} bearbeiten"><span class="number">${i+1}</span><span class="info"><strong>${esc(t.enabled?t.name:`Zeile ${i+1} ist leer`)}</strong><small>${esc(rhythm(t))}</small></span><span class="chevron">›</span></button>`).join('')}</div><button class="subtle-link" data-action="templates">Andere Vorlage wählen</button><div class="actions"><button class="quiet" data-action="welcome">Zurück</button><button class="primary" data-action="clock" ${!draft.some(t=>t.enabled)?'disabled':''}>Weiter zur Uhrzeit</button></div>${!draft.some(t=>t.enabled)?'<p class="hint">Bitte mindestens eine Aufgabe einrichten.</p>':''}`;
  if(page==='clock')html=`<p class="eyebrow">2 / Uhrzeit</p><h1>Stimmt die Zeit?</h1><p class="muted">${clockMode==='phone'?'Vom Handy oder Rechner vorgeschlagen, für Berlin angezeigt.':'Deine manuell gewählte Zeit läuft ab jetzt weiter.'}</p><label class="field"><span>Datum und Uhrzeit in Berlin</span><input id="clock-input" type="datetime-local" step="1" min="2000-01-01T01:00" max="2037-12-31T23:59" value="${esc(berlin(clockEpoch()))}"></label><button class="subtle-link" data-action="phone-time">Aktuelle Gerätezeit verwenden</button><label class="field"><span>Zeitzone</span><input value="Deutschland · Berlin" disabled></label><p class="hint">✓ Sommerzeit automatisch</p><div class="note warning">Nach einem Neustart übernimmt TikDo die Uhrzeit automatisch, wenn Heim-WLAN und Zeitserver erreichbar sind. Ohne diese Verbindung bitte die Uhrzeit erneut bestätigen.</div><div class="actions"><button class="quiet" data-action="tasks">Zurück</button><button class="primary" data-action="preview">Weiter zur Vorschau</button></div>`;
  if(page==='preview'&&preview)html=`<p class="eyebrow">3 / Vorschau</p><h1>So sieht es aus.</h1><p class="muted">Bitte Namen, Reihenfolge und Wiederholungen prüfen.</p>${preview.state.tasks.map((t,i)=>`<div class="summary-row"><strong>${i+1}. ${esc(t.enabled?t.name:'Diese Zeile bleibt leer')}</strong><small>${esc(rhythm(t))}</small>${t.enabled?`<div class="next">${esc(labels[t.status])}${t.next.length?' · Nächster Start: '+esc(prettyStart(t.next[0])):''}</div>`:''}</div>`).join('')}<p class="hint">Uhrzeit: ${esc(prettyStart(preview.state.localTime))} · Berlin</p>${preview.changedRows.length?`<div class="note">Neue oder geänderte Zeitpläne starten neu: Zeile ${preview.changedRows.join(', ')}. Reine Namensänderungen behalten den Status.</div>`:''}${preview.clearedRows.length?`<div class="note warning">Diese Bestätigungen werden beim Speichern zurückgesetzt: Zeile ${preview.clearedRows.join(', ')}.</div>`:''}${preview.requiresRestart||restartPeriods?`<div class="note warning"><strong>Gespeicherte Durchläufe liegen in der Zukunft.</strong><p>Prüfe die Uhrzeit. Falls das ein alter Teststand ist, kannst du alle Durchläufe mit der gewählten Zeit neu beginnen. Dabei werden alle Bestätigungen gelöscht.</p><label class="check"><input id="restart-periods" type="checkbox" ${restartPeriods?'checked':''}><span>Alle Durchläufe neu starten und Bestätigungen zurücksetzen</span></label></div>`:''}<div class="actions"><button class="quiet" data-action="clock">Zurück</button><button class="primary" id="save-button" data-action="save" ${preview.requiresRestart?'disabled':''}>${saveAttempt?'Erneut speichern':mode==='simulator'?'Auf diesem Rechner speichern':'Auf TikDo speichern'}</button></div><p class="hint">Erst die Bestätigung auf der nächsten Seite bedeutet, dass gespeichert wurde.</p>`;
  if(page==='saved')html=`<div class="success-icon">✓</div><p class="eyebrow">3 / Gespeichert</p><h1>${mode==='simulator'?'Auf diesem Rechner':'Auf TikDo'} gespeichert.</h1><p>Deine Aufgaben und Zeitpläne sind übernommen.</p><ul class="benefits"><li>${remote.tasks.filter(t=>t.enabled).length} Aufgaben eingerichtet</li><li>Uhrzeit übernommen</li></ul><div class="actions"><button class="quiet" data-action="tasks">Aufgaben noch ändern</button><button class="primary" data-action="offline">Weiter</button></div>`;
  if(page==='offline')html=networkScreen();
  if(page==='training')html=`<p class="eyebrow">5 / Ausprobieren</p><h1>${remoteTrainingDone?'Geschafft!':'Ein erstes Häkchen.'}</h1><p class="muted">${remoteTrainingDone?'So bestätigst du eine Aufgabe. Halte die Taste zwei Sekunden, um sie zurückzunehmen.':'Drücke die oberste Taste kurz und lasse sie wieder los.'}</p><div class="test-card"><span class="pill">Separate Testaufgabe</span><div class="test-circle ${remoteTrainingDone?'done':''}">${remoteTrainingDone?'✓':'○'}</div><strong>${remoteTrainingDone?'Erledigt':'Noch offen'}</strong></div><p class="hint">Die Testaufgabe wird nicht gespeichert. Deine echten Aufgaben bleiben unverändert.</p>${mode==='simulator'?'<div class="actions"><button data-action="sim-short">Tastendruck simulieren</button><button data-action="sim-long">Langes Halten simulieren</button></div>':''}<div class="actions"><button class="primary" data-action="finish">${remoteTrainingDone?'Einrichtung abschließen':'Test überspringen & abschließen'}</button></div><p class="hint">Beim Abschließen wird das Geräte-WLAN ausgeschaltet. Deine Aufgaben bleiben auf TikDo.</p>`;
  if(page==='finished')html=`<div class="success-icon">✓</div><p class="eyebrow">Bereit für euren Alltag</p><h1>Ein guter Anfang.</h1><p>Deine Aufgaben sind gespeichert. Mit den Tasten kannst du sie jetzt abhaken.</p><div class="note">Die Einrichtung ist geschlossen. Du kannst dich wieder mit deinem gewohnten WLAN verbinden.</div><p class="hint">Zum erneuten Bearbeiten die Einrichtung am TikDo wieder öffnen. Am Testboard: BOOT im laufenden Betrieb drei Sekunden halten und loslassen.</p>`;
  if(page==='expired')html=`<p class="eyebrow">Einrichtung pausiert</p><h1>Die Sitzung ist beendet.</h1><p>Öffne die Einrichtung am TikDo erneut und verbinde dich wieder mit seinem WLAN.</p><p class="hint">Gespeicherte Aufgaben bleiben erhalten. Ein ungespeicherter Entwurf bleibt in dieser geöffneten Seite, bis du sie neu lädst.</p><div class="actions"><button class="primary" data-action="reconnect">Erneut verbinden</button></div>`;
  app.innerHTML=shell(html);if(focus)app.focus({preventScroll:true});
}
function manualTime(value){
  const full=value.length===16?value+':00':value;if(!/^\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}$/.test(full))throw new Error('Bitte Datum und Uhrzeit vollständig eingeben.');
  const nominal=Date.parse(full+'Z');const matches=[nominal-3600000,nominal-7200000].filter(x=>berlin(x)===full);
  if(matches.length!==1)throw new Error('Diese Ortszeit ist wegen der Zeitumstellung nicht eindeutig. Bitte die aktuelle Gerätezeit oder eine andere Uhrzeit wählen.');
  if(matches[0]<946684800000||matches[0]>2145916799000)throw new Error('Bitte eine Uhrzeit zwischen 2000 und 2037 wählen.');
  clockMode='manual';manualEpoch=matches[0];manualStarted=performance.now();
}
function formBody(id){
  const f=new URLSearchParams({revision:remote.revision,timezone:'Europe/Berlin',utc:new Date(clockEpoch()).toISOString().slice(0,19)+'Z',restartPeriods:restartPeriods?'1':'0'});
  if(id)f.set('requestId',id);
  draft.forEach((t,i)=>{for(const [key,val] of Object.entries({enabled:t.enabled?'1':'0',name:t.name,repeat:t.repeat,time:t.time,days:t.days,anchor:t.anchor}))f.set(`t${i}_${key}`,String(val));});return f.toString();
}
function requestId(){const a=new Uint32Array(4);crypto.getRandomValues(a);return Array.from(a,x=>x.toString(16).padStart(8,'0')).join('');}
async function showPreview(){if(clockError)throw new Error(clockError);preview=await api('preview',formBody());page='preview';saveAttempt=null;render();}
let editIndex=-1, remoteTrainingDone=false;
function openEditor(i){editIndex=i;const t=draft[i];dialog.innerHTML=`<p class="eyebrow">Aufgabe ${i+1}</p><h2 id="editor-title">Aufgabe bearbeiten</h2><p class="hint">Diese Zeile gehört immer zur Taste ${i+1}.</p><form id="edit-form"><label class="field"><span>Name</span><input id="task-name" name="name" value="${esc(t.name)}" autocomplete="off" required><small class="counter"><span>Bis zu 32 Zeichen</span><span id="name-count"></span></small></label><label class="field"><span>Wiederholung</span><select id="task-repeat"><option value="daily" ${t.repeat==='daily'?'selected':''}>Täglich</option><option value="every2" ${t.repeat==='every2'?'selected':''}>Alle zwei Tage</option><option value="weekdays" ${t.repeat==='weekdays'?'selected':''}>Wochentage</option></select></label><div id="day-options" class="field"><span>Welche Tage?</span><div class="weekdays">${weekdays.map((d,j)=>`<label class="weekday"><input type="checkbox" name="weekday" value="${1<<j}" ${t.days&(1<<j)?'checked':''}><span>${d}</span></label>`).join('')}</div></div><label id="anchor-option" class="field"><span>Erster Tag</span><input id="task-anchor" type="date" value="${esc(t.anchor||today())}" min="2000-01-01" max="2037-12-31"></label><label class="field"><span>Neuer Durchlauf ab</span><input id="task-time" type="time" value="${esc(t.time)}" required></label><div id="editor-next" class="note"></div><p id="editor-error" class="error" role="alert"></p><div class="actions"><button type="button" data-action="cancel-edit">Abbrechen</button><button class="primary" type="submit">Änderungen übernehmen</button></div><button class="subtle-link danger" type="button" data-action="disable-row">Diese Zeile leer lassen</button></form>`;dialog.showModal();updateEditor();document.querySelector('#task-name').focus();}
function editorTask(){return {enabled:true,name:document.querySelector('#task-name').value.trim(),repeat:document.querySelector('#task-repeat').value,time:document.querySelector('#task-time').value,days:Array.from(dialog.querySelectorAll('[name=weekday]:checked')).reduce((n,x)=>n+Number(x.value),0),anchor:document.querySelector('#task-anchor').value};}
function updateEditor(){const t=editorTask();document.querySelector('#day-options').hidden=t.repeat!=='weekdays';document.querySelector('#anchor-option').hidden=t.repeat!=='every2';document.querySelector('#name-count').textContent=Array.from(t.name).length+'/32';const next=t.time&&(t.repeat!=='every2'||t.anchor)?nextStarts(t):[];document.querySelector('#editor-next').textContent=(t.repeat==='daily'?'Beim ersten Einrichten sofort offen. ':t.repeat==='every2'?'Fester Rhythmus, unabhängig vom Abhaken. ':'')+(next.length?'Nächste Starts: '+next.map(prettyStart).join(' · '):'Bitte die Wiederholung vervollständigen.');}
dialog.addEventListener('input',updateEditor);dialog.addEventListener('change',updateEditor);
dialog.addEventListener('submit',e=>{e.preventDefault();const t=editorTask();let error='';if(!t.name||Array.from(t.name).length>32||new TextEncoder().encode(t.name).length>63)error='Bitte einen kürzeren Namen mit höchstens 32 Zeichen eingeben.';else if(t.repeat==='weekdays'&&!t.days)error='Bitte mindestens einen Wochentag wählen.';else if(t.repeat==='every2'&&!t.anchor)error='Bitte einen ersten Tag wählen.';if(error){document.querySelector('#editor-error').textContent=error;return;}draft[editIndex]=t;dirty=true;preview=null;saveAttempt=null;dialog.close();render();});
function applyTemplate(which){
  if(draft.some(t=>t.enabled)&&!confirm('Die Vorlage ersetzt deinen Entwurf. Auf TikDo wird erst nach deiner Speicherbestätigung etwas geändert.'))return;
  draft=Array.from({length:6},emptyTask);
  const names=which==='morgen'?['Aufstehen','Zähne putzen','Frühstücken','Anziehen','Tasche packen','Los geht’s']:['Hasen füttern','Trinkflasche füllen','Ranzen packen','Lesen','Zimmer aufräumen','Pflanzen gießen'];
  if(which!=='empty'){draft=draft.map((t,i)=>({...t,enabled:true,name:names[i]}));if(which==='alltag'){draft[1].repeat=draft[2].repeat='weekdays';draft[1].days=draft[2].days=31;draft[2].time='16:00';draft[3].time='17:00';draft[4].repeat='weekdays';draft[4].days=21;draft[4].time='16:00';draft[5].repeat='every2';draft[5].anchor=dayPlus(today(),1);}}
  dirty=true;preview=null;page='tasks';render();
}
document.addEventListener('change',async e=>{try{if(e.target.id==='clock-input'){clockError='Bitte Datum und Uhrzeit prüfen.';manualTime(e.target.value);clockError='';dirty=true;saveAttempt=null;}if(e.target.id==='restart-periods'){restartPeriods=e.target.checked;await showPreview();}}catch(error){if(e.target.id==='clock-input')clockError=error.message;fail(error);}});
document.addEventListener('click',async e=>{
  const edit=e.target.closest('[data-edit]');if(edit){openEditor(Number(edit.dataset.edit));touch();return;}
  const button=e.target.closest('[data-action]');if(!button||busy)return;const action=button.dataset.action;
  if(action==='dismiss'){document.querySelector('#message').hidden=true;return;}
  busy=true;button.disabled=true;
  try {
    if(action==='begin'){page=remote.tasks.some(t=>t.enabled)?'tasks':'templates';render();}
    else if(action==='offline'){const current=await api('state');networkClockValid=current.state.clockValid;networkState=await api('network');page='offline';render();}
    else if(action.startsWith('wifi-')){await networkAction(action);}
    else if(['tasks','clock','templates','welcome'].includes(action)){page=action;saveAttempt=null;render();}
    else if(action==='template')applyTemplate(document.querySelector('[name=template]:checked').value);
    else if(action==='cancel-edit')dialog.close();
    else if(action==='disable-row'){draft[editIndex]=emptyTask();dirty=true;preview=null;saveAttempt=null;dialog.close();render();}
    else if(action==='phone-time'){clockMode='phone';clockError='';saveAttempt=null;dirty=true;render();}
    else if(action==='preview')await showPreview();
    else if(action==='save'){
      if(!saveAttempt)saveAttempt=formBody(requestId());button.textContent='Wird gespeichert …';
      const data=await api('save',saveAttempt);remote=data.state;draft=clone(remote.tasks);dirty=false;saved=true;restartPeriods=false;saveAttempt=null;page='saved';render();
    }
    else if(action==='training'){await api('training/start',{});remoteTrainingDone=false;page='training';render();}
    else if(action==='sim-short'||action==='sim-long'){await api('sim-button',{long:action==='sim-long'?'1':'0'});await poll();}
    else if(action==='finish'){await api('finish',{});ended=true;page='finished';render();document.querySelector('#session').textContent='Einrichtung abgeschlossen';}
    else if(action==='extend'){await api('touch',{});secondsLeft=600;touchAt=Date.now();}
    else if(action==='reconnect'){await load(true);}
    else if(action==='retry'){await load(false);}
    touch();
  } catch(error){if(action==='save'){button.textContent='Erneut speichern';if(error.code===409)saveAttempt=null;}fail(error);}
  finally{busy=false;if(button.isConnected&&!(button.id==='save-button'&&preview?.requiresRestart))button.disabled=false;if(page==='offline'&&networkState)updateNetwork();}
});
window.addEventListener('beforeunload',e=>{if(dirty&&!ended){e.preventDefault();e.returnValue='';}});
document.addEventListener('input',()=>touch());
async function load(keepDraft=false){
  try{const data=await api('state');token=data.token;secondsLeft=data.secondsLeft;mode=data.mode||'device';remote=data.state;ended=false;if(!keepDraft){draft=clone(remote.tasks);dirty=false;}preview=null;saveAttempt=null;page=keepDraft?'tasks':'welcome';render();}
  catch(e){app.innerHTML=`<section class="panel"><h1>TikDo noch nicht erreicht.</h1><p>${esc(e.message)}</p><p>Mit dem Geräte-WLAN verbunden bleiben. Falls gefragt, „Ohne Internet verwenden“ wählen.</p><button class="primary" data-action="retry">Erneut versuchen</button></section>`;}
}
let polling=false;
async function poll(){
  if(polling||ended||!token)return;polling=true;
  try{const data=await api('state');secondsLeft=data.secondsLeft;
    if(token!==data.token){page='expired';ended=true;render();return;}
    if(page==='offline'){networkClockValid=data.state.clockValid;networkClockConflict=data.state.clockValid&&data.state.tasks.some(t=>t.status==='clockUnknown');networkState=await api('network');updateNetwork();}
    if(page==='training'&&remoteTrainingDone!==data.trainingDone){remoteTrainingDone=data.trainingDone;render(false);}
    const el=document.querySelector('#session');el.innerHTML=secondsLeft<=60?`Einrichtung endet in ${secondsLeft} s.<button data-action="extend">Zeit verlängern</button>`:'Einrichtung aktiv · Änderungen erst nach Speichern';
  }catch(e){if(e.code===410){ended=true;page='expired';render();}else{document.querySelector('#session').textContent='Verbindung prüfen · Entwurf bleibt in dieser Seite';}}
  finally{polling=false;}
}
function networkStatus(){
  const n=networkState;if(!n)return 'Netzwerkstatus wird geladen …';
  const text={offline:'Ohne Heim-WLAN',connecting:'Verbindung wird geprüft …',connected:'Mit Heim-WLAN verbunden',retry:'Heim-WLAN nicht erreichbar. TikDo versucht es automatisch erneut.',error:'Verbindung prüfen'};
  const sync=n.lastSyncUtc?`Zuletzt automatisch abgeglichen: ${prettyStart(berlin(n.lastSyncUtc*1000))} · Berlin`:(n.state==='connected'?(networkClockValid?'Uhrzeit vom Internet wird noch abgerufen. Die bestätigte Gerätezeit läuft weiter.':'Zeitserver noch nicht erreicht. Noch keine gültige Uhrzeit: bitte warten oder unter Uhrzeit manuell bestätigen.'):'Nach einem Neustart wird eine gültige Uhrzeit benötigt.');
  return `<strong>${esc(text[n.state]||n.state)}</strong>${n.ssid?`<p>${esc(n.ssid)}</p>`:''}<p>${esc(sync)}</p>${n.pending?'<p>Das neue Netz wird erst nach erfolgreicher Verbindung gespeichert. Bei einem Fehler bleiben bisherige WLAN-Daten erhalten.</p>':''}${n.error?`<p class="error" role="alert">${esc(n.error)}</p>`:''}${networkClockConflict?'<p class="error">Die aktuelle Uhrzeit liegt vor einem gespeicherten Aufgabendurchlauf. Bitte unter „Uhrzeit“ prüfen; Bestätigungen werden nicht automatisch gelöscht.</p>':''}`;
}
function networkOptions(){return '<option value="">Netzwerk auswählen oder Namen unten eingeben</option>'+(networkState?.networks||[]).map((n,i)=>`<option value="${i}" ${n.supported?'':'disabled'}>${esc(n.ssid)} · ${n.rssi} dBm${n.open?' · offen':''}${n.supported?'':' · nicht unterstützt'}</option>`).join('');}
function networkContinuePrimary(){return Boolean(networkState?.configured&&!networkState?.pending);}
function networkScreen(){
  const n=networkState;
  return `<p class="eyebrow">4 / Verbindung · freiwillig</p><h1>Die Zeit kommt von selbst.</h1><p class="muted">Verbinde TikDo mit deinem Heim-WLAN für die automatische Uhrzeit. Aufgaben und Tasten funktionieren auch ohne diese Verbindung.</p>${mode==='simulator'?'<div class="note">WLAN-Demo: „Demo Zuhause“ oder „Demo ohne Internet“ wählen. Testpasswort: <strong>flipdo-demo</strong>. Keine echten Zugangsdaten eingeben. Der Mac verbindet sich nicht mit einem anderen WLAN; die Demo-Verbindung wird nicht dauerhaft gespeichert.</div>':''}<div id="network-status" class="note" aria-live="polite">${networkStatus()}</div><button data-action="wifi-scan" id="wifi-scan" ${n?.scanning||n?.state==='connecting'?'disabled':''}>${n?.scanning?'Suche läuft …':'WLAN suchen'}</button><label class="field"><span>Gefundene 2,4-GHz-Netzwerke</span><select id="wifi-choice">${networkOptions()}</select></label><label class="field"><span>Netzwerkname (auch versteckte Netze)</span><input id="wifi-ssid" maxlength="32" autocomplete="off" value="${esc(n?.savedSsid||'')}"></label><label class="field"><span>Heim-WLAN-Passwort</span><input id="wifi-password" type="password" autocomplete="off" maxlength="64"></label><label class="check"><input id="wifi-open" type="checkbox"><span>Mein Heimnetz hat kein Passwort</span></label><p class="hint">WPA2 schützt das Geräte-WLAN. Die Einrichtung verwendet lokales HTTP ohne TLS. Nur in vertrauter Umgebung verwenden und den angezeigten Schlüssel geheim halten. Die WLAN-Daten liegen unverschlüsselt im Gerätespeicher.</p><div class="actions"><button class="${networkContinuePrimary()?'quiet':'primary'}" id="wifi-connect" data-action="wifi-connect" ${n?.pending?'disabled':''}>Verbinden und speichern</button></div><p class="hint">Bis zu 30 Sekunden. Beim Wechsel des Funkkanals kann die Verbindung kurz unterbrechen. Mit dem TikDo-WLAN verbunden bleiben.</p><div class="actions"><button class="${networkContinuePrimary()?'primary':'quiet'}" data-action="wifi-next" id="wifi-next">${n?.pending?'Versuch abbrechen & weiter':n?.configured?'WLAN beibehalten & weiter':'Ohne Heim-WLAN weiter'}</button></div><button class="subtle-link danger" id="wifi-forget" data-action="wifi-forget" ${n?.configured?'':'hidden'}>Gespeichertes Heim-WLAN entfernen</button><div class="actions"><button class="quiet" data-action="welcome">Zur Startseite</button></div>`;
}
function updateNetwork(){
  if(page!=='offline')return;
  const status=document.querySelector('#network-status');if(status)status.innerHTML=networkStatus();
  const choice=document.querySelector('#wifi-choice');
  if(choice){const options=networkOptions();if(choice.dataset.options!==options){const old=choice.value;choice.innerHTML=options;choice.value=old;choice.dataset.options=options;}}
  const n=networkState;
  const scan=document.querySelector('#wifi-scan');if(scan){scan.disabled=n.scanning||n.state==='connecting';scan.textContent=n.scanning?'Suche läuft …':'WLAN suchen';}
  const connect=document.querySelector('#wifi-connect');if(connect){connect.disabled=n.pending;connect.className=networkContinuePrimary()?'quiet':'primary';}
  const forget=document.querySelector('#wifi-forget');if(forget)forget.hidden=!n.configured;
  const next=document.querySelector('#wifi-next');if(next){next.className=networkContinuePrimary()?'primary':'quiet';next.textContent=n.pending?'Versuch abbrechen & weiter':n.configured?'WLAN beibehalten & weiter':'Ohne Heim-WLAN weiter';}
}
async function networkAction(action){
  if(action==='wifi-scan'){networkState=await api('network/scan',{});updateNetwork();}
  else if(action==='wifi-connect'){
    const ssid=document.querySelector('#wifi-ssid').value,password=document.querySelector('#wifi-password').value,open=document.querySelector('#wifi-open').checked;
    if(!ssid||new TextEncoder().encode(ssid).length>32)throw new Error('Bitte einen Netzwerknamen mit höchstens 32 UTF-8-Bytes eingeben.');
    if(open&&password)throw new Error('Für ein offenes Heimnetz bitte das Passwortfeld leeren.');
    networkState=await api('network/connect',{ssid,password,open:open?'1':'0'});document.querySelector('#wifi-password').value='';updateNetwork();
  }else if(action==='wifi-forget'){
    if(!confirm('Gespeichertes Heim-WLAN entfernen? Aufgaben bleiben erhalten. Nach einem Neustart muss die Uhrzeit ohne Heim-WLAN wieder bestätigt werden.'))return;
    networkState=await api('network/forget',{});render();
  }else if(action==='wifi-next'){
    networkState=await api('network/cancel',{});
    await api('training/start',{});remoteTrainingDone=false;page='training';render();
  }
}
document.addEventListener('change',e=>{
  if(e.target.id==='wifi-choice'&&e.target.value!==''){
    const n=networkState.networks[Number(e.target.value)];if(!n)return;
    document.querySelector('#wifi-ssid').value=n.ssid;document.querySelector('#wifi-open').checked=n.open;document.querySelector('#wifi-password').value='';
  }
});
load();setInterval(poll,2000);
