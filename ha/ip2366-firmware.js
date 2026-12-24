/* IP2366 powerbank: choose a firmware file and update the display. The work is done by the ip2366_powerbank integration. */
class Ip2366Firmware extends HTMLElement {
  constructor(){
    super();
    const r=this.attachShadow({mode:"open"});
    r.innerHTML=`<style>
    ha-card{display:block}
    button{display:flex;align-items:center;gap:16px;width:100%;box-sizing:border-box;padding:10px 16px 10px 18px;border:none;background:none;color:var(--primary-text-color);font:inherit;text-align:start;cursor:pointer;border-radius:8px}
    button:hover,button:focus-visible{background:rgba(180,205,235,.08)}
    button:disabled{opacity:.5;cursor:default;background:none}
    ha-icon{color:var(--state-icon-color,#44739e);flex:none}
    b{display:block;font-size:14px;font-weight:500}
    small{display:block;margin-top:2px;font-size:12px;color:var(--secondary-text-color);overflow-wrap:anywhere}
    #state{padding:6px 18px 10px;font-size:13px;overflow-wrap:anywhere}
    #state.bad{color:var(--error-color,#db4437)}
    #bar{height:6px;margin:0 18px 10px;border-radius:3px;background:rgba(180,205,235,.18);overflow:hidden}
    #bar i{display:block;height:100%;width:0;background:#4bdac2;transition:width .3s}
    [hidden]{display:none!important}
    </style><ha-card>
    <button id="pick"><ha-icon icon="mdi:folder-upload-outline"></ha-icon><span><b>Вибрати файл прошивки</b><small>firmware.bin</small></span></button>
    <button id="go" disabled><ha-icon icon="mdi:upload"></ha-icon><span><b>Оновити дисплей</b><small id="last"></small></span></button>
    <div id="state" role="status"></div><div id="bar" hidden><i></i></div>
    <input id="file" type="file" accept=".bin" hidden></ha-card>`;
    this.el=id=>r.getElementById(id);
    this.el("pick").onclick=()=>this.el("file").click();
    this.el("file").onchange=e=>{const f=e.target.files[0];e.target.value="";if(f)this.send(f)};
    this.el("go").onclick=()=>{
      if(confirm("Оновити дисплей повербанка до версії "+this.a.version+"? Триває менше хвилини, живлення не вимикай."))this.post("update");
    };
  }
  setConfig(c){this.config=c}
  getCardSize(){return 3}
  set hass(h){
    this.h=h;
    const s=h.states["sensor.ip2366_display_firmware"];
    if(s===this.s&&this.drawn)return;
    if(s!==this.s)this.note="";
    this.s=s;this.draw();
  }
  draw(){
    this.drawn=true;
    const s=this.s,a=this.a=s?.attributes||{},admin=this.h?.user?.is_admin,off=!s||!admin||a.busy||this.wait;
    this.el("pick").disabled=off;
    this.el("go").disabled=off||!a.version;
    this.el("last").textContent=a.last_version?"Останнє оновлення: "+a.last_version+", "+a.last_time:"";
    const text=!s?"Немає інтеграції ip2366_powerbank: додай її та перезапусти HA":!admin?"Оновлювати може лише адміністратор":this.note||s.state+(a.percent!=null?" "+a.percent+"%":"");
    this.el("state").textContent=text;
    this.el("state").classList.toggle("bad",!s||!!this.note||!!a.failed);
    this.el("bar").hidden=!a.busy;
    this.el("bar").firstElementChild.style.width=(a.percent||0)+"%";
  }
  send(file){
    if(file.size>64512){this.note="Це не прошивка дисплея: файл завеликий";return this.draw()}
    this.post("firmware",file);
  }
  async post(what,body){
    this.wait=true;this.note="";this.draw();
    try{
      const resp=await this.h.fetchWithAuth("/api/ip2366_powerbank/"+what,{method:"POST",headers:{"Content-Type":"application/octet-stream"},body});
      const data=await resp.json().catch(()=>({}));
      if(!resp.ok)this.note=data.message||"Помилка "+resp.status;
    }catch{this.note="Немає зв’язку з HA"}
    finally{this.wait=false;this.draw()}
  }
}
if(!customElements.get("ip2366-firmware"))customElements.define("ip2366-firmware",Ip2366Firmware);
