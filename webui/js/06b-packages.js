function pPackages(){
  const d=S.pkg||{repo_url:'',auto_restore:'1',tmp_total_kb:0,tmp_free_kb:0,opt_used_kb:0,jffs_total_kb:0,jffs_used_kb:0,index_count:0,installed:[],available:[],auto_list:[]};
  const busy=S.pkgBusy?' disabled':'';
  const tTot=Number(d.tmp_total_kb)||0,tFree=Number(d.tmp_free_kb)||0,tUsed=Math.max(0,tTot-tFree);
  const tPct=tTot>0?Math.round(tUsed*100/tTot):0;
  const instMap={};
  (d.installed||[]).forEach(x=>{instMap[x.name]=x;});
  const rows=[];
  const seen={};
  (d.available||[]).forEach(x=>{seen[x.name]=true;rows.push(x);});
  (d.installed||[]).forEach(x=>{if(!seen[x.name])rows.push({name:x.name,version:x.version,size:0,installed_kb:x.installed_kb||0,depends:x.depends||'',description:x.description||'',installed:true,installed_version:x.version});});
  const q=String(S.pkgQ||'').trim().toLowerCase();
  const filt=rows.filter(x=>{
    if(S.pkgF==='installed'&&!x.installed)return false;
    if(S.pkgF==='available'&&x.installed)return false;
    if(!q)return true;
    return (x.name+' '+(x.description||'')+' '+(x.depends||'')).toLowerCase().indexOf(q)>=0;
  });
  const tblRows=filt.length?filt.map(x=>{
    const hasUpd=x.installed&&x.installed_version&&x.version&&x.installed_version!==x.version;
    const badge=x.installed?(hasUpd?'<span class="u w">Update</span>':'<span class="u">Installed</span>'):'<span class="u" style="opacity:.6">Available</span>';
    const szTxt=x.size?fmtB(x.size):(x.installed_kb?x.installed_kb+' KB':'-');
    const acts=x.installed
      ?`${hasUpd?`<button type="button" class="t s p"${busy} onclick="wpkgAct('upgrade','${esc(x.name)}')">Upgrade</button>`:''}<button type="button" class="t s d"${busy} onclick="wpkgAct('remove','${esc(x.name)}')">Remove</button>`
      :`<button type="button" class="t s p"${busy} onclick="wpkgAct('install','${esc(x.name)}')">Install</button>`;
    return `<tr><td><b>${esc(x.name)}</b></td><td>${esc(x.installed?(x.installed_version||x.version):x.version)}${hasUpd?' &rarr; '+esc(x.version):''}</td><td>${esc(szTxt)}</td><td>${esc(x.depends||'-')}</td><td>${esc(x.description||'')}</td><td>${badge}</td><td class="r">${acts}</td></tr>`;
  }).join(''):`<tr><td colspan="7" style="text-align:center;opacity:.7">${rows.length?'No matching packages.':'No package index loaded. Connect internet and click "Update Index".'}</td></tr>`;

  return `<div class="p"><h2>Package Storage &amp; Repository<span class="u${tFree<2048?' w':''}">RAM /tmp: ${tFree} KB free</span></h2>
    <div class="f">
      <label>Package Storage</label><div class="r" style="align-items:center"><div style="flex:1;min-width:120px;height:10px;background:#2a313a;border-radius:5px;overflow:hidden"><div style="width:${tPct}%;height:100%;background:${tFree<2048?'#d97706':'#2563eb'}"></div></div><span>/opt: <b>${Number(d.opt_used_kb)||0} KB</b> &middot; Installed: <b>${(d.installed||[]).length}</b> &middot; Index: <b>${Number(d.index_count)||0}</b></span></div>
      <label>Auto-Restore List</label><div><code>${(d.auto_list&&d.auto_list.length)?esc(d.auto_list.join(', ')):'(empty)'}</code></div>
      <label>Repository URL</label><div class="r"><input id="pkgrepo" value="${esc(d.repo_url||'')}" placeholder="https://github.com/.../releases/download/packages-v1"><label class="c"><input type="checkbox" id="pkgauto"${d.auto_restore!=='0'?' checked':''}>Auto-restore on boot</label><button type="button" class="t s p"${busy} onclick="savePkgRepo()">Save Repo</button></div>
      <label>Actions</label><div class="r">
        <button type="button" class="t p"${busy} onclick="wpkgAct('update','')">Update Index</button>
        <button type="button" class="t"${busy} onclick="wpkgAct('restore','')">Restore Saved</button>
        <button type="button" class="t"${busy} onclick="wpkgAct('clean','')">Clean Cache</button>
        <button type="button" class="t s"${busy} onclick="loadPkgs()">Refresh</button>
      </div>
    </div>
  </div>
  <div class="p"><h2>Package Catalog</h2>
    <div class="r" style="margin-bottom:8px">
      <input id="pkgq" value="${esc(S.pkgQ||'')}" placeholder="Filter packages..." oninput="S.pkgQ=this.value;renPkgKeepFocus()">
      <button type="button" class="t s${S.pkgF==='all'?' p':''}" onclick="S.pkgF='all';ren()">All (${rows.length})</button>
      <button type="button" class="t s${S.pkgF==='installed'?' p':''}" onclick="S.pkgF='installed';ren()">Installed (${(d.installed||[]).length})</button>
      <button type="button" class="t s${S.pkgF==='available'?' p':''}" onclick="S.pkgF='available';ren()">Available (${rows.filter(x=>!x.installed).length})</button>
    </div>
    <div style="overflow-x:auto"><table><thead><tr><th>Package</th><th>Version</th><th>Size</th><th>Depends</th><th>Description</th><th>Status</th><th></th></tr></thead><tbody>${tblRows}</tbody></table></div>
  </div>
  <div class="p"><h2>Package Manager Console</h2><pre id="pkgout">${esc(S.pkgOut||'Ready.')}</pre></div>`;
}

function renPkgKeepFocus(){
  const pos=($('pkgq')&&$('pkgq').selectionStart)||0;
  ren();
  const el=$('pkgq');
  if(el){el.focus();try{el.setSelectionRange(pos,pos);}catch{}}
}

async function loadPkgs(){
  try{
    const d=await getJ('/cgi-bin/wpkg.cgi?action=status&_t='+Date.now());
    S.pkg=d;
    if(P[T]&&P[T][2]==='packages')ren();
  }catch(err){
    S.pkgOut='Error loading package status: '+err.message;
    if($('pkgout'))$('pkgout').textContent=S.pkgOut;
  }
}

async function wpkgAct(action,pkg){
  if(S.pkgBusy)return;
  if(action==='remove'&&!confirm('Remove package "'+pkg+'" from /opt?'))return;
  S.pkgBusy=true;
  S.pkgOut=`Running wpkg ${action}${pkg?' '+pkg:''}...`;
  if(P[T]&&P[T][2]==='packages')ren();
  try{
    const txt=await postForm('/cgi-bin/wpkg.cgi',{action,pkg:pkg||''});
    const j=JSON.parse(txt);
    if(j.state&&typeof j.state==='object')S.pkg=j.state;
    S.pkgOut=j.output||(j.status==='success'?'Done.':'Failed.');
    msg(j.status==='success'?('wpkg '+action+' complete'):('wpkg '+action+' failed'));
  }catch(err){
    S.pkgOut='Error: '+err.message;
    msg('wpkg error: '+err.message);
  }finally{
    S.pkgBusy=false;
    if(P[T]&&P[T][2]==='packages')ren();
  }
}

async function savePkgRepo(){
  if(S.pkgBusy)return;
  const repo_url=($('pkgrepo')?.value||'').trim();
  const auto_restore=$('pkgauto')?.checked?'1':'0';
  if(!/^https?:\/\//.test(repo_url))return msg('Repo URL must start with http:// or https://');
  S.pkgBusy=true;
  S.pkgOut='Saving repository settings...';
  if(P[T]&&P[T][2]==='packages')ren();
  try{
    const txt=await postForm('/cgi-bin/wpkg.cgi',{action:'set_repo',repo_url,auto_restore});
    const j=JSON.parse(txt);
    if(j.state&&typeof j.state==='object')S.pkg=j.state;
    S.pkgOut=j.output||'Repository saved.';
    S.dirty=false;
    msg(j.status==='success'?'Repository saved':'Failed saving repo');
  }catch(err){
    S.pkgOut='Error: '+err.message;
    msg(err.message);
  }finally{
    S.pkgBusy=false;
    if(P[T]&&P[T][2]==='packages')ren();
  }
}
