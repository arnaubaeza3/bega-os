// Bega OS — el DOM de Bega Web, escrito en JavaScript y ejecutado por QuickJS. Creado por Arnau.
//
// Convierte el HTML de la página en un árbol de nodos (document, elementos, textos), ofrece a
// los scripts de la web las funciones de un navegador (document, window, eventos, temporizadores,
// fetch...) y, cuando la página cambia, vuelve a escribir el HTML para que Bega lo dibuje.
// Lo que viene del C: __bega.log(texto), __bega.fetch(id, url, método, cuerpo, cabeceras), __bega.now(),
// __bega.notify(texto), __bega.nav(url), __bega.url (dirección de la página).
(function (G) {
'use strict';
const B = G.__bega;
const VOID = new Set(['area','base','br','col','embed','hr','img','input','link','meta','param','source','track','wbr']);
const RAWTXT = new Set(['script','style','textarea','title','xmp','noscript']);
const ENT = { amp:'&', lt:'<', gt:'>', quot:'"', apos:"'", nbsp:' ', copy:'©', reg:'®', hellip:'…', mdash:'—', ndash:'–',
  laquo:'«', raquo:'»', middot:'·', bull:'•', euro:'€', iexcl:'¡', iquest:'¿', aacute:'á', eacute:'é', iacute:'í', oacute:'ó',
  uacute:'ú', ntilde:'ñ', Aacute:'Á', Eacute:'É', Iacute:'Í', Oacute:'Ó', Uacute:'Ú', Ntilde:'Ñ', uuml:'ü', ccedil:'ç', times:'×',
  rsquo:'’', lsquo:'‘', rdquo:'”', ldquo:'“', trade:'™', deg:'°', shy:'',
  AElig:'Æ', Acirc:'Â', Agrave:'À', Aring:'Å', Atilde:'Ã', Auml:'Ä', Ccedil:'Ç', Dagger:'‡', ETH:'Ð', Ecirc:'Ê', Egrave:'È', Euml:'Ë', Icirc:'Î', Igrave:'Ì', Iuml:'Ï', OElig:'Œ', Ocirc:'Ô', Ograve:'Ò', Omega:'Ω', Oslash:'Ø', Otilde:'Õ', Ouml:'Ö', Prime:'″', Scaron:'Š', THORN:'Þ', Ucirc:'Û', Ugrave:'Ù', Uuml:'Ü', Yacute:'Ý', Yuml:'Ÿ', acirc:'â', acute:'´', aelig:'æ', agrave:'à', alpha:'α', aring:'å', asymp:'≈', atilde:'ã', auml:'ä', bdquo:'„', beta:'β', brvbar:'¦', cedil:'¸', cent:'¢', circ:'ˆ', clubs:'♣', curren:'¤', dagger:'†', darr:'↓', delta:'δ', diams:'♦', divide:'÷', ecirc:'ê', egrave:'è', emsp:' ', ensp:' ', equiv:'≡', eth:'ð', euml:'ë', fnof:'ƒ', frac12:'½', frac14:'¼', frac34:'¾', frasl:'⁄', gamma:'γ', ge:'≥', harr:'↔', hearts:'♥', icirc:'î', igrave:'ì', infin:'∞', iuml:'ï', lambda:'λ', larr:'←', le:'≤', lrm:'‎', lsaquo:'‹', macr:'¯', micro:'µ', minus:'−', mu:'μ', ne:'≠', not:'¬', ocirc:'ô', oelig:'œ', ograve:'ò', oline:'‾', omega:'ω', ordf:'ª', ordm:'º', oslash:'ø', otilde:'õ', ouml:'ö', para:'¶', permil:'‰', pi:'π', plusmn:'±', pound:'£', prime:'′', rarr:'→', rlm:'‏', rsaquo:'›', sbquo:'‚', scaron:'š', sect:'§', sigma:'σ', spades:'♠', sup1:'¹', sup2:'²', sup3:'³', szlig:'ß', theta:'θ', thinsp:' ', thorn:'þ', tilde:'˜', uarr:'↑', ucirc:'û', ugrave:'ù', uml:'¨', yacute:'ý', yen:'¥', yuml:'ÿ', zwj:'‍', zwnj:'‌' };
function decode(s) {
  if (s.indexOf('&') < 0) return s;
  return s.replace(/&(#x[0-9a-fA-F]+|#[0-9]+|[a-zA-Z]+);?/g, (m, e) => {
    if (e[0] === '#') { const c = e[1] === 'x' || e[1] === 'X' ? parseInt(e.slice(2), 16) : parseInt(e.slice(1), 10); try { return String.fromCodePoint(c); } catch (_) { return m; } }
    return ENT[e] !== undefined ? ENT[e] : m;
  });
}
const escT = s => String(s == null ? '' : s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');
const escA = s => String(s).replace(/&/g, '&amp;').replace(/"/g, '&quot;');
let dirty = false, version = 0;
function touch() { dirty = true; version++; }
// Los polyfills (core-js) cambian el Promise global por uno suyo que, a su vez, usa MutationObserver para sus
// microtareas: si las del observador fueran por ese Promise, se esperarían la una a la otra para siempre
const NPromise = Promise;
// ---------------- MutationObserver de verdad (Knockout, Vue 2 y otros lo usan para su cola de tareas) ----------------
const moRegs = [];                                     // { o, target, opts }
const moWith = new Set(); let moPending = false;
function moQueue(rec) {
  if (!moRegs.length) return;
  const t = rec.target, seen = new Set();
  for (const reg of moRegs) {
    const o = reg.opts, ob = reg.o;
    if (seen.has(ob)) continue;
    if (reg.target !== t && !(o.subtree && reg.target.contains && reg.target.contains(t))) continue;
    if (rec.type === 'attributes') { if (!o.attributes) continue; if (o.attributeFilter && !o.attributeFilter.includes(rec.attributeName)) continue; }
    else if (rec.type === 'childList') { if (!o.childList) continue; }
    else if (rec.type === 'characterData') { if (!o.characterData) continue; }
    seen.add(ob);
    const r = { type: rec.type, target: t, addedNodes: nodeList(rec.addedNodes || []), removedNodes: nodeList(rec.removedNodes || []),
                previousSibling: rec.previousSibling || null, nextSibling: rec.nextSibling || null,
                attributeName: rec.attributeName || null, attributeNamespace: null,
                oldValue: (rec.type === 'attributes' && o.attributeOldValue) || (rec.type === 'characterData' && o.characterDataOldValue) ? (rec.oldValue === undefined ? null : rec.oldValue) : null };
    ob._recs.push(r); moWith.add(ob);
    if (!moPending) { moPending = true; NPromise.resolve().then(moDeliver); }
  }
}
function moDeliver() {
  moPending = false;
  for (const ob of Array.from(moWith)) { moWith.delete(ob); if (!ob._recs.length) continue; const r = ob._recs; ob._recs = []; try { ob._cb.call(ob, r, ob); } catch (e) { report(e); } }
}
function moChild(target, added, removed, prev, next) { if (moRegs.length) moQueue({ type: 'childList', target, addedNodes: added, removedNodes: removed, previousSibling: prev, nextSibling: next }); }
class MutationObserver_ {
  constructor(cb) { if (typeof cb !== 'function') throw new TypeError('MutationObserver: hace falta una función'); this._cb = cb; this._recs = []; }
  observe(target, opts) {
    if (!target || !target.nodeType) throw new TypeError('MutationObserver.observe: no es un nodo');
    opts = Object.assign({}, opts || {});
    if (opts.attributeOldValue || opts.attributeFilter) opts.attributes = opts.attributes !== false;
    if (opts.characterDataOldValue) opts.characterData = opts.characterData !== false;
    if (!opts.childList && !opts.attributes && !opts.characterData) throw new TypeError("MutationObserver.observe: falta childList, attributes o characterData");
    const r = moRegs.find(x => x.o === this && x.target === target); if (r) r.opts = opts; else moRegs.push({ o: this, target, opts });
  }
  disconnect() { for (let i = moRegs.length - 1; i >= 0; i--) if (moRegs[i].o === this) moRegs.splice(i, 1); this._recs = []; }
  takeRecords() { const r = this._recs; this._recs = []; return r; }
}
let clickId = 1; const clickMap = new Map();
// <img>: Bega descarga y dibuja las imágenes por su cuenta; al JS se le avisa con «load» poco después (como en Chrome)
function imgLoadSoon(el, n) { if (el._ldq && !n) return; el._ldq = true; addTimer(() => { const s = el.getAttribute('src'); if (s && B.cv_natural && (n | 0) < 80) { const r = B.cv_natural(absURL(s)); if (!r[0]) { imgLoadSoon(el, (n | 0) + 1); return; } } el._ldq = false; if (s || el.getAttribute('srcset')) el.dispatchEvent(new Event_('load')); }, n ? 100 : 30, [], false); }   // para <canvas>: espera a tener los píxeles (máx. ~8 s)
// Cajas reales: Bega maqueta la página y le devuelve al JS dónde ha quedado cada elemento (data-bega-n)
let nidc = 0, nidMap = new Map(), boxes = new Map(), boxScroll = 0, fsEl = null;

// ---------------- Eventos ----------------
class Event_ {
  constructor(type, o) { o = o || {}; this.type = type; this.bubbles = !!o.bubbles; this.cancelable = !!o.cancelable; this.detail = o.detail;
    this.defaultPrevented = false; this._stop = false; this.target = null; this.currentTarget = null; this.timeStamp = B.now(); this.isTrusted = false; }
  preventDefault() { this.defaultPrevented = true; }
  stopPropagation() { this._stop = true; }
  stopImmediatePropagation() { this._stop = true; this._stopNow = true; }
  composedPath() { const p = []; for (let n = this.target; n; n = n.parentNode) p.push(n); p.push(G); return p; }
  // API antigua (document.createEvent + initEvent): la usan Knockout, jQuery viejo y muchos scripts
  initEvent(type, bubbles, cancelable) { this.type = String(type); this.bubbles = !!bubbles; this.cancelable = !!cancelable; this.defaultPrevented = false; this._stop = this._stopNow = false; }
  initCustomEvent(type, bubbles, cancelable, detail) { this.initEvent(type, bubbles, cancelable); this.detail = detail; }
  initUIEvent(type, bubbles, cancelable, view, detail) { this.initEvent(type, bubbles, cancelable); this.view = view; this.detail = detail; }
  initMouseEvent(type, bubbles, cancelable, view, detail, sx, sy, cx, cy, ctrl, alt, shift, meta, button, related) {
    this.initUIEvent(type, bubbles, cancelable, view, detail); this.screenX = sx || 0; this.screenY = sy || 0; this.clientX = cx || 0; this.clientY = cy || 0;
    this.ctrlKey = !!ctrl; this.altKey = !!alt; this.shiftKey = !!shift; this.metaKey = !!meta; this.button = button || 0; this.relatedTarget = related || null; }
  initKeyboardEvent(type, bubbles, cancelable, view, key) { this.initUIEvent(type, bubbles, cancelable, view, 0); this.key = key || ''; }
  get returnValue() { return !this.defaultPrevented; } set returnValue(v) { if (v === false) this.defaultPrevented = true; }
  get cancelBubble() { return this._stop; } set cancelBubble(v) { if (v) this._stop = true; }
  get srcElement() { return this.target; }
}
// foco: cambia document.activeElement y avisa con blur/focusout al que lo pierde y focus/focusin al que lo gana
function focusEv(el, t, bub, rel) { try { const e = new Event_(t, { bubbles: bub }); e.relatedTarget = rel || null; el.dispatchEvent(e); } catch (x) { report(x); } }
function setFocus(el) {
  const old = document.activeElement; if (old === el) return;
  document.activeElement = el;
  if (old && old !== document.body && old.dispatchEvent) { focusEv(old, 'blur', false, el); focusEv(old, 'focusout', true, el); }
  if (el && el !== document.body && el.dispatchEvent) { focusEv(el, 'focus', false, old); focusEv(el, 'focusin', true, old); }
}
class EventTarget_ {
  addEventListener(t, f, o) {
    if (!f) return; if (!this._ls) this._ls = Object.create(null);
    const l = this._ls[t] || (this._ls[t] = []);
    if (l.some(x => x.f === f)) return;
    l.push({ f, once: !!(o && typeof o === 'object' && o.once) });
    if (this.nodeType === 1 && (t === 'click' || t === 'mousedown' || t === 'pointerdown' || t === 'touchstart' || t === 'mouseup' || t === 'pointerup')) this._clickable();
    if (t === 'load' && this.localName === 'img') imgLoadSoon(this);
  }
  removeEventListener(t, f) { const l = this._ls && this._ls[t]; if (!l) return; const i = l.findIndex(x => x.f === f); if (i >= 0) l.splice(i, 1); }
  _fire(ev) {
    ev.currentTarget = this;
    const on = this['_on' + ev.type]; if (typeof on === 'function') { try { if (on.call(this, ev) === false) ev.preventDefault(); } catch (e) { report(e); } }
    const l = this._ls && this._ls[ev.type]; if (!l) return;
    for (const x of l.slice()) { if (x.once) this.removeEventListener(ev.type, x.f); try { typeof x.f === 'function' ? x.f.call(this, ev) : x.f.handleEvent(ev); } catch (e) { report(e); } if (ev._stopNow) break; }
  }
  dispatchEvent(ev) {
    ev.target = this;
    const path = []; for (let n = this; n; n = n.parentNode || (ev.composed !== false && n.host && n.nodeType === 11 ? n.host : null)) path.push(n);
    if (this.nodeType && this.isConnected) path.push(G);
    for (const n of path) { n._fire(ev); if (ev._stop || !ev.bubbles) break; }
    return !ev.defaultPrevented;
  }
}
function report(e) { B.log('Error: ' + (e && e.message ? e.message : String(e)) + (e && e.stack ? '\n' + String(e.stack).split('\n').slice(0, 3).join('\n') : '')); }

// ---------------- Nodos ----------------
class Node_ extends EventTarget_ {
  constructor(type, name) { super(); this.nodeType = type; this.nodeName = name; this.parentNode = null; this.childNodes = []; }
  get ownerDocument() { return document; }
  get parentElement() { return this.parentNode && this.parentNode.nodeType === 1 ? this.parentNode : null; }
  get firstChild() { return this.childNodes[0] || null; }
  get lastChild() { return this.childNodes[this.childNodes.length - 1] || null; }
  get nextSibling() { const p = this.parentNode; if (!p) return null; const c = p.childNodes; return c[c.indexOf(this) + 1] || null; }
  get previousSibling() { const p = this.parentNode; if (!p) return null; const c = p.childNodes, i = c.indexOf(this); return i > 0 ? c[i - 1] : null; }
  get isConnected() { let n = this; for (;;) { while (n.parentNode) n = n.parentNode; if (n.nodeType === 11 && n.host) n = n.host; else break; } return n === document; }
  hasChildNodes() { return this.childNodes.length > 0; }
  contains(o) { for (let n = o; n; n = n.parentNode) if (n === this) return true; return false; }
  getRootNode() { let n = this; while (n.parentNode) n = n.parentNode; return n; }
  _adopt(n) {
    if (n.nodeType === 11) { const k = n.childNodes.slice(); n.childNodes = []; k.forEach(c => c.parentNode = null); return k; }
    if (n.parentNode) n.parentNode.removeChild(n);
    return [n];
  }
  appendChild(n) { const l = this._adopt(n); const prev = this.childNodes[this.childNodes.length - 1] || null; for (const c of l) { c.parentNode = this; this.childNodes.push(c); } touch(); if (l.length) moChild(this, l, [], prev, null); newScripts(l); if (ceReg.size) ceInserted(l); return n; }
  insertBefore(n, ref) {
    if (!ref) return this.appendChild(n);
    const list = this._adopt(n); let i = this.childNodes.indexOf(ref); if (i < 0) i = this.childNodes.length;
    const prev = this.childNodes[i - 1] || null;
    for (const c of list) { c.parentNode = this; this.childNodes.splice(i++, 0, c); }
    touch(); if (list.length) moChild(this, list, [], prev, ref); newScripts(list); if (ceReg.size) ceInserted(list); return n;
  }
  removeChild(n) { const i = this.childNodes.indexOf(n); if (i >= 0) { const was = ceReg.size && n.isConnected; const prev = this.childNodes[i - 1] || null, next = this.childNodes[i + 1] || null; if (moRegs.length) moChild(this, [], [n], prev, next); this.childNodes.splice(i, 1); n.parentNode = null; touch(); if (was) ceRemoved(n); } return n; }
  replaceChild(n, old) { this.insertBefore(n, old); return this.removeChild(old); }
  remove() { if (this.parentNode) this.parentNode.removeChild(this); }
  _nodes(args) { return args.map(a => typeof a === 'object' && a && a.nodeType ? a : document.createTextNode(String(a))); }
  append(...a) { for (const n of this._nodes(a)) this.appendChild(n); }
  prepend(...a) { const f = this.firstChild; for (const n of this._nodes(a)) this.insertBefore(n, f); }
  before(...a) { const p = this.parentNode; if (p) for (const n of this._nodes(a)) p.insertBefore(n, this); }
  after(...a) { const p = this.parentNode; if (!p) return; let r = this.nextSibling; for (const n of this._nodes(a)) p.insertBefore(n, r); }
  replaceWith(...a) { const p = this.parentNode; if (!p) return; this.before(...a); this.remove(); }
  replaceChildren(...a) { const old = this.childNodes; for (const c of old) c.parentNode = null; this.childNodes = []; if (old.length) moChild(this, [], old, null, null); this.append(...a); }
  get textContent() { if (this.nodeType === 3 || this.nodeType === 8) return this.data; let s = ''; for (const c of this.childNodes) if (c.nodeType !== 8) s += c.textContent; return s; }
  set textContent(v) { if (this.nodeType === 3 || this.nodeType === 8) { this.data = v; return; } const old = this.childNodes; for (const c of old) c.parentNode = null; this.childNodes = []; if (old.length) moChild(this, [], old, null, null); if (v !== '' && v != null) this.appendChild(new Text_(String(v))); touch(); }
  get nodeValue() { return this.nodeType === 3 || this.nodeType === 8 ? this.data : null; }
  set nodeValue(v) { if (this.nodeType === 3 || this.nodeType === 8) this.data = v; }
  cloneNode(deep) {
    let c;
    if (this.nodeType === 3) c = new Text_(this.data); else if (this.nodeType === 8) c = new Comment_(this.data);
    else if (this.nodeType === 11) c = new Fragment_();
    else { c = new Element_(this.localName); c._attrs = this._attrs.map(a => [a[0], a[1]]); }
    if (deep) for (const k of this.childNodes) c.appendChild(k.cloneNode(true));
    return c;
  }
  compareDocumentPosition(o) { return this.contains(o) ? 20 : 4; }
  isEqualNode(o) { return o && o.outerHTML === this.outerHTML; }
  isSameNode(o) { return o === this; }
  normalize() {}
}
Node_.ELEMENT_NODE = 1; Node_.TEXT_NODE = 3; Node_.COMMENT_NODE = 8; Node_.DOCUMENT_NODE = 9; Node_.DOCUMENT_FRAGMENT_NODE = 11;
// .data de los textos: al cambiarlo hay que repintar y avisar a los MutationObserver (Knockout escribe textNode.data = ... directamente)
function setCData(n, v) { const o = n._data; v = String(v); if (o === v) return; n._data = v; touch(); if (moRegs.length) moQueue({ type: 'characterData', target: n, oldValue: o }); }
class CharacterData_ extends Node_ {
  get data() { return this._data; } set data(v) { setCData(this, v); } get length() { return this._data.length; }
  substringData(o, c) { return this._data.substr(o, c); } appendData(d) { this.data = this._data + d; } insertData(o, d) { this.data = this._data.slice(0, o) + d + this._data.slice(o); }
  deleteData(o, c) { this.data = this._data.slice(0, o) + this._data.slice(o + c); } replaceData(o, c, d) { this.data = this._data.slice(0, o) + d + this._data.slice(o + c); }
}
class DocumentType_ extends Node_ { constructor(name, pub, sys) { super(10, String(name)); this.name = String(name); this.publicId = pub || ''; this.systemId = sys || ''; } }
class Text_ extends CharacterData_ { constructor(d) { super(3, '#text'); this._data = d === undefined ? '' : String(d); } get wholeText() { return this.data; } splitText(i) { const t = new Text_(this.data.slice(i)); this.data = this.data.slice(0, i); this.after(t); return t; } }
class Comment_ extends CharacterData_ { constructor(d) { super(8, '#comment'); this._data = d === undefined ? '' : String(d); } }
class Fragment_ extends Node_ { constructor() { super(11, '#document-fragment'); } }

class TokenList_ {
  constructor(el) { this._el = el; }
  _get() { return (this._el.getAttribute('class') || '').split(/\s+/).filter(Boolean); }
  _set(l) { this._el.setAttribute('class', l.join(' ')); }
  get length() { return this._get().length; }
  get value() { return this._el.getAttribute('class') || ''; }
  item(i) { return this._get()[i] || null; }
  contains(c) { return this._get().includes(c); }
  add(...c) { const l = this._get(); for (const x of c) if (!l.includes(x)) l.push(x); this._set(l); }
  remove(...c) { this._set(this._get().filter(x => !c.includes(x))); }
  toggle(c, f) { const has = this.contains(c); if (f === undefined ? has : !f) { this.remove(c); return false; } this.add(c); return true; }
  replace(a, b) { const l = this._get(); const i = l.indexOf(a); if (i < 0) return false; l[i] = b; this._set(l); return true; }
  forEach(f) { this._get().forEach(f); }
  [Symbol.iterator]() { return this._get()[Symbol.iterator](); }
  toString() { return this.value; }
}
function camel(p) { return p.replace(/-([a-z])/g, (m, c) => c.toUpperCase()); }
function kebab(p) { return p.replace(/[A-Z]/g, c => '-' + c.toLowerCase()); }
// NodeList/HTMLCollection: las listas de Bega son arrays, pero el constructor no puede ser Array mismo: los
// polyfills (core-js) les ponen Symbol.toStringTag al prototipo, y entonces todos los arrays decían ser
// «[object HTMLCollection]» (RequireJS dejaba de verlos como arrays y Moodle no cargaba nada)
function ListCtor(name) {
  const C = { [name]: class extends Array { static [Symbol.hasInstance](o) { return Array.isArray(o); } } }[name];
  return C;
}
// Bega no anima con CSS: style.animation* es undefined, así las páginas no esperan un «animationend» que nunca llega
const NOANIM = /^(webkit|Webkit|Moz|moz|O|ms)?[Aa]nimation/;
function makeStyle(el) {
  const parse = () => { const o = {}; (el.getAttribute('style') || '').split(';').forEach(d => { const i = d.indexOf(':'); if (i > 0) o[d.slice(0, i).trim().toLowerCase()] = d.slice(i + 1).trim(); }); return o; };
  const write = o => { const s = Object.keys(o).filter(k => o[k] !== '' && o[k] != null).map(k => k + ': ' + o[k]).join('; '); if (s) el.setAttribute('style', s); else el.removeAttribute('style'); };
  const api = {
    setProperty(k, v) { const o = parse(); o[k.toLowerCase()] = v == null ? '' : String(v); write(o); },
    getPropertyValue(k) { return parse()[k.toLowerCase()] || ''; },
    removeProperty(k) { const o = parse(); const v = o[k.toLowerCase()] || ''; delete o[k.toLowerCase()]; write(o); return v; },
    get cssText() { return el.getAttribute('style') || ''; }, set cssText(v) { el.setAttribute('style', String(v)); },
    get length() { return Object.keys(parse()).length; }, item(i) { return Object.keys(parse())[i] || ''; },
  };
  return new Proxy(api, {
    get(t, k) { if (k in t) return t[k]; if (typeof k !== 'string') return undefined; const v = parse()[kebab(k)]; if (!v && NOANIM.test(k)) return undefined; return v || ''; },
    set(t, k, v) { if (k === 'cssText') { t.cssText = v; return true; } const o = parse(); o[kebab(String(k))] = v == null ? '' : String(v); write(o); return true; },
  });
}
// <a> y <area>: protocol, host, pathname… como en Chrome (HTMLHyperlinkElementUtils)
const HYPER = ['protocol', 'host', 'hostname', 'port', 'pathname', 'search', 'hash', 'origin', 'username', 'password'];
function hyperURL(el) { const h = el.getAttribute('href'); if (h == null) return null; try { return new URL_(absURL(h)); } catch (e) { return null; } }
const REFLECT = ['id', 'title', 'lang', 'dir', 'name', 'type', 'alt', 'src', 'href', 'rel', 'target', 'action', 'method', 'placeholder', 'role', 'for', 'content', 'charset', 'width', 'height', 'colspan', 'rowspan', 'min', 'max', 'step', 'pattern', 'accept', 'autocomplete', 'tabIndex'];
// innerText: como en Chrome, sin <script>/<style> y con saltos de línea entre bloques
const IT_SKIP = new Set(['script', 'style', 'template', 'noscript', 'head', 'title', 'meta', 'link']);
const IT_BLOCK = new Set(['p', 'div', 'section', 'article', 'header', 'footer', 'main', 'nav', 'aside', 'h1', 'h2', 'h3', 'h4', 'h5', 'h6', 'li', 'ul', 'ol', 'tr', 'table', 'form', 'blockquote', 'pre', 'figure', 'figcaption', 'dl', 'dt', 'dd', 'address', 'fieldset', 'hr', 'details', 'summary', 'dialog', 'body', 'html']);
function innerTextOf(el) {
  let o = '';
  const go = n => {
    if (n.nodeType === 3) { o += n.data.replace(/\s+/g, ' '); return; }
    if (n.nodeType !== 1 && n.nodeType !== 9 && n.nodeType !== 11) return;
    const t = n.localName; if (IT_SKIP.has(t) || (n.hasAttribute && n.hasAttribute('hidden'))) return;
    if (t === 'br') { o += '\n'; return; }
    const b = IT_BLOCK.has(t); if (b && o && !o.endsWith('\n')) o += '\n';
    for (const c of n.childNodes) go(c);
    if (t === 'td' || t === 'th') o += '\t'; else if (b && !o.endsWith('\n')) o += '\n';
  };
  for (const c of el.childNodes) go(c);
  return o.replace(/[ \t]*\n[ \t]*/g, '\n').replace(/\n{3,}/g, '\n\n').replace(/^\n+|\n+$/g, '');
}
const TAGP = Object.create(null);           // etiqueta -> prototipo (HTMLDivElement, HTMLInputElement…), se rellena más abajo
let ceUp = null;
class Element_ extends Node_ {
  constructor(name) { const n = String(name).toLowerCase(); super(1, n.toUpperCase()); this.localName = n; this._attrs = []; this._style = null;
    if (new.target === Element_) { const P = TAGP[n] || (n.indexOf('-') > 0 ? HTMLElement_.prototype : null); if (P) Object.setPrototypeOf(this, P); } }
  get tagName() { return this.nodeName; }
  get namespaceURI() { return 'http://www.w3.org/1999/xhtml'; }
  getAttribute(n) { n = String(n).toLowerCase(); const a = this._attrs.find(x => x[0] === n); return a ? a[1] : null; }
  setAttribute(n, v) { n = String(n).toLowerCase(); v = String(v); const a = this._attrs.find(x => x[0] === n); const old = a ? a[1] : null; if (a) a[1] = v; else this._attrs.push([n, v]); if (this._ce) ceAttr(this, n, old, v); if (n.startsWith('on')) this._clickable(); if ((n === 'src' || n === 'srcset') && this.localName === 'img' && (this._onload || (this._ls && this._ls.load))) imgLoadSoon(this); touch(); if (moRegs.length) moQueue({ type: 'attributes', target: this, attributeName: n, oldValue: old }); }
  removeAttribute(n) { n = String(n).toLowerCase(); const i = this._attrs.findIndex(x => x[0] === n); if (i >= 0) { const old = this._attrs[i][1]; this._attrs.splice(i, 1); touch(); if (this._ce) ceAttr(this, n, old, null); if (moRegs.length) moQueue({ type: 'attributes', target: this, attributeName: n, oldValue: old }); } }
  hasAttribute(n) { return this.getAttribute(n) !== null; }
  toggleAttribute(n, f) { const h = this.hasAttribute(n); if (f === undefined ? h : !f) { this.removeAttribute(n); return false; } this.setAttribute(n, ''); return true; }
  getAttributeNames() { return this._attrs.map(a => a[0]); }
  get attributes() { const l = this._attrs.map(a => ({ name: a[0], value: a[1], nodeName: a[0], nodeValue: a[1] })); l.getNamedItem = n => l.find(a => a.name === n) || null; l.item = i => l[i] || null; return l; }
  hasAttributes() { return this._attrs.length > 0; }
  setAttributeNS(ns, n, v) { this.setAttribute(n, v); } getAttributeNS(ns, n) { return this.getAttribute(n); } removeAttributeNS(ns, n) { this.removeAttribute(n); }
  get className() { return this.getAttribute('class') || ''; } set className(v) { this.setAttribute('class', v); }
  get classList() { return new TokenList_(this); }
  get style() { return this._style || (this._style = makeStyle(this)); } set style(v) { this.setAttribute('style', v); }
  get dataset() {
    const el = this;
    return new Proxy(Object.create(DOMStringMap_.prototype), { get(t, k) { return typeof k === 'string' ? el.getAttribute('data-' + kebab(k)) ?? undefined : k === Symbol.toStringTag ? 'DOMStringMap' : undefined; }, getPrototypeOf() { return DOMStringMap_.prototype; },
      set(t, k, v) { el.setAttribute('data-' + kebab(String(k)), v); return true; }, deleteProperty(t, k) { el.removeAttribute('data-' + kebab(String(k))); return true; },
      has(t, k) { return el.hasAttribute('data-' + kebab(String(k))); },
      ownKeys() { return el._attrs.filter(a => a[0].startsWith('data-')).map(a => camel(a[0].slice(5))); },
      getOwnPropertyDescriptor(t, k) { return { enumerable: true, configurable: true, value: el.getAttribute('data-' + kebab(String(k))) }; } });
  }
  get children() { return this.childNodes.filter(c => c.nodeType === 1); }
  get childElementCount() { return this.children.length; }
  get firstElementChild() { return this.children[0] || null; }
  get lastElementChild() { const c = this.children; return c[c.length - 1] || null; }
  get nextElementSibling() { for (let n = this.nextSibling; n; n = n.nextSibling) if (n.nodeType === 1) return n; return null; }
  get previousElementSibling() { for (let n = this.previousSibling; n; n = n.previousSibling) if (n.nodeType === 1) return n; return null; }
  get innerHTML() { return this.childNodes.map(c => ser(c)).join(''); }
  set innerHTML(v) { const old = this.childNodes; for (const c of old) c.parentNode = null; this.childNodes = []; if (ceReg.size && this.isConnected) for (const c of old) ceRemoved(c); const mo = moRegs.length; parseInto(this, String(v == null ? '' : v)); touch(); if (mo && (old.length || this.childNodes.length)) moChild(this, this.childNodes.slice(), old, null, null); if (ceReg.size) ceInserted(this.childNodes); }
  get outerHTML() { return ser(this); }
  set outerHTML(v) { const f = document.createDocumentFragment(); parseInto(f, String(v)); this.replaceWith(f); }
  get innerText() { return innerTextOf(this); } set innerText(v) { this.textContent = v; }
  get outerText() { return this.textContent; }
  insertAdjacentHTML(pos, html) { const f = document.createDocumentFragment(); parseInto(f, String(html)); this.insertAdjacentElement(pos, f); }
  insertAdjacentText(pos, t) { this.insertAdjacentElement(pos, document.createTextNode(t)); }
  insertAdjacentElement(pos, el) {
    pos = String(pos).toLowerCase();
    if (pos === 'beforebegin') this.parentNode && this.parentNode.insertBefore(el, this);
    else if (pos === 'afterbegin') this.insertBefore(el, this.firstChild);
    else if (pos === 'beforeend') this.appendChild(el);
    else if (pos === 'afterend') this.parentNode && this.parentNode.insertBefore(el, this.nextSibling);
    return el;
  }
  querySelector(s) { return qsa(this, s, true)[0] || null; }
  querySelectorAll(s) { return nodeList(qsa(this, s, false)); }
  getElementsByTagName(t) { t = t.toLowerCase(); return nodeList(walk(this).filter(e => t === '*' || e.localName === t)); }
  getElementsByClassName(c) { const cs = c.split(/\s+/).filter(Boolean); return nodeList(walk(this).filter(e => { const l = e.classList; return cs.every(x => l.contains(x)); })); }
  matches(s) { return parseSel(s).some(sel => matchSel(this, sel)); }
  webkitMatchesSelector(s) { return this.matches(s); }
  closest(s) { const g = parseSel(s); for (let n = this; n && n.nodeType === 1; n = n.parentNode) if (g.some(sel => matchSel(n, sel))) return n; return null; }
  // Tamaño aproximado (el JS no ve la maquetación de Bega): anchura del padre o la del estilo, altura del
  // estilo; html/body ocupan la ventana y un hijo único hereda la altura de su padre (los reproductores lo miden).
  _rb() { return this._nid ? boxes.get(this._nid) : undefined; }
  _box() {
    const rb = this._rb(); if (rb) return [rb[2], rb[3]];
    const vw = G.innerWidth || 1280, vh = G.innerHeight || 800;
    if (this === document.documentElement || this === document.body) return [vw, vh];
    const p = this.parentNode && this.parentNode.nodeType === 1 ? this.parentNode._box() : [vw, vh];
    const st = this._style ? this._style : null, inl = this.getAttribute('style') || '';
    const val = k => { const m = new RegExp('(?:^|;)\\s*' + k + '\\s*:\\s*([0-9.]+)(px|%|vh|vw)?', 'i').exec(inl); return m ? (m[2] === '%' ? p[k === 'width' ? 0 : 1] * m[1] / 100 : m[2] === 'vh' ? vh * m[1] / 100 : m[2] === 'vw' ? vw * m[1] / 100 : +m[1]) : null; };
    let w = val('width'), h = val('height');
    const attrw = +this.getAttribute('width'), attrh = +this.getAttribute('height');
    if (w == null) w = attrw > 0 ? attrw : p[0];
    if (h == null) { const kids = this.parentNode ? this.parentNode.childNodes.filter(c => c.nodeType === 1 && c.localName !== 'script' && c.localName !== 'style') : []; h = attrh > 0 ? attrh : kids.length === 1 && kids[0] === this ? p[1] : 20; }
    void st; return [Math.round(w), Math.round(h)];
  }
  getBoundingClientRect() { const rb = this._rb(); if (rb) { const x = rb[0], y = rb[1] - boxScroll; return { x, y, top: y, left: x, right: x + rb[2], bottom: y + rb[3], width: rb[2], height: rb[3], toJSON() { return this; } }; }
    const [w, h] = this._box(); return { x: 0, y: 0, top: 0, left: 0, right: w, bottom: h, width: w, height: h, toJSON() { return this; } }; }
  getClientRects() { return [this.getBoundingClientRect()]; }
  get offsetWidth() { return this._box()[0]; } get offsetHeight() { return this._box()[1]; } get clientWidth() { return this._box()[0]; } get clientHeight() { return this._box()[1]; }
  get offsetTop() { const a = this._rb(), p = this.parentElement && this.parentElement._rb && this.parentElement._rb(); return a ? Math.round(a[1] - (p ? p[1] : 0)) : 0; }
  get offsetLeft() { const a = this._rb(), p = this.parentElement && this.parentElement._rb && this.parentElement._rb(); return a ? Math.round(a[0] - (p ? p[0] : 0)) : 0; }
  get offsetParent() { return this.parentElement; }
  get scrollWidth() { const b = this._box(); return b[0]; } get scrollHeight() { const b = this._box(); return b[1]; } scrollTop = 0; scrollLeft = 0;
  requestFullscreen() { return enterFs(this); } webkitRequestFullscreen() { return enterFs(this); } webkitRequestFullScreen() { return enterFs(this); }
  scrollIntoView() {} scrollTo() {} scroll() {} focus() { setFocus(this); } blur() { if (document.activeElement === this) setFocus(document.body); }
  click() { const ev = new MouseEvent_('click', { bubbles: true, cancelable: true }); const ok = this.dispatchEvent(ev); if (ok) defaultAction(this); }
  animate() { return { finished: Promise.resolve(), cancel() {}, play() {}, pause() {}, onfinish: null }; }
  attachShadow(o) { if (this._shadow) throw new DOMException_("Failed to execute 'attachShadow' on 'Element': Shadow root cannot be created on a host which already hosts a shadow tree.", 'NotSupportedError');
    const f = new ShadowRoot_(); f.host = this; f.mode = (o && o.mode) || 'open'; f.delegatesFocus = !!(o && o.delegatesFocus); this._shadow = f; if (f.mode === 'open') this._openShadow = f; touch(); return f; }
  get shadowRoot() { return this._openShadow || null; }
  get hidden() { return this.hasAttribute('hidden'); } set hidden(v) { this.toggleAttribute('hidden', !!v); }
  get value() { if (this.localName === 'textarea') return this._value ?? this.textContent; if (this.localName === 'select') { const o = this.querySelector('option[selected]') || this.querySelector('option'); return o ? (o.getAttribute('value') ?? o.textContent) : ''; } return this._value ?? (this.getAttribute('value') || ''); }
  set value(v) { this._value = String(v); if (this.localName === 'input') this.setAttribute('value', v); touch(); }
  get checked() { return this.hasAttribute('checked'); } set checked(v) { this.toggleAttribute('checked', !!v); }
  get disabled() { return this.hasAttribute('disabled'); } set disabled(v) { this.toggleAttribute('disabled', !!v); }
  get selected() { return this.hasAttribute('selected'); } set selected(v) { this.toggleAttribute('selected', !!v); }
  get options() { return this.querySelectorAll('option'); }
  get selectedIndex() { return Math.max(0, this.querySelectorAll('option').findIndex(o => o.selected)); }
  set selectedIndex(i) { const o = this.querySelectorAll('option'); o.forEach((x, k) => { if (k === (i | 0)) x.setAttribute('selected', ''); else x.removeAttribute('selected'); }); }
  get form() { return this.closest('form'); }
  get elements() { const l = this.querySelectorAll('input,select,textarea,button,fieldset,output,object'); l.namedItem = n => l.find(e => e.getAttribute('id') === n || e.getAttribute('name') === n) || null; for (const e of l) { const k = e.getAttribute('name') || e.getAttribute('id'); if (k && !(k in l)) l[k] = e; } return l; }
  submit() { formSubmit(this, false); } requestSubmit(sb) { formSubmit(this, true, sb); } reset() { this.dispatchEvent(new Event_('reset', { bubbles: true, cancelable: true })); }
  checkValidity() { return true; } reportValidity() { return true; }
  get text() { return this.textContent; } set text(v) { this.textContent = v; }
  get content() { if (this.localName !== 'template') return this.getAttribute('content'); if (!this._content) { const f = document.createDocumentFragment(); for (const c of this.childNodes) f.appendChild(c.cloneNode(true)); this._content = f; } return this._content; }
  set content(v) { if (this.localName !== 'template') this.setAttribute('content', v); }
  get complete() { return true; } get naturalWidth() { const s = this.localName === 'img' && this.src; const r = s && B.cv_natural ? B.cv_natural(s) : null; return r && r[0] ? r[0] : +this.getAttribute('width') || 0; } get naturalHeight() { const s = this.localName === 'img' && this.src; const r = s && B.cv_natural ? B.cv_natural(s) : null; return r && r[1] ? r[1] : +this.getAttribute('height') || 0; }
  get sheet() { return sheetOf(this); }
  get adoptedStyleSheets() { return this._adopted || (this._adopted = []); } set adoptedStyleSheets(v) { this._adopted = Array.from(v || []); touch(); }
  _clickable() { if (!this._cid) { this._cid = clickId++; clickMap.set(this._cid, this); touch(); } }
}
for (const p of REFLECT) {
  const a = p === 'tabIndex' ? 'tabindex' : p === 'for' ? 'for' : p;
  if (!Object.getOwnPropertyDescriptor(Element_.prototype, p)) Object.defineProperty(Element_.prototype, p, { get() { const v = this.getAttribute(a); if (p === 'href' || p === 'src' || p === 'action') return v == null ? '' : absURL(v); return v == null ? '' : v; }, set(v) { this.setAttribute(a, v); }, configurable: true });
}
for (const k of HYPER) if (!Object.getOwnPropertyDescriptor(Element_.prototype, k)) Object.defineProperty(Element_.prototype, k, {
  get() { if (this.localName !== 'a' && this.localName !== 'area') return undefined; const u = hyperURL(this); return u ? u[k] : (k === 'origin' ? 'null' : ''); },
  set(v) { if (this.localName !== 'a' && this.localName !== 'area') return; const u = hyperURL(this) || new URL_(B.url); if (k === 'origin') return; if (k === 'hash') u.hash = v ? (String(v)[0] === '#' ? v : '#' + v) : ''; else if (k === 'search') u.search = v ? (String(v)[0] === '?' ? v : '?' + v) : ''; else if (k === 'protocol') u.protocol = String(v).replace(/:?$/, ':'); else u[k] = v; if (k === 'hostname' || k === 'port') u.host = u.hostname + (u.port ? ':' + u.port : ''); if (k === 'host') { u.hostname = String(v).replace(/:\d+$/, ''); u.port = (String(v).match(/:(\d+)$/) || [])[1] || ''; } this.setAttribute('href', u.href); }, configurable: true });
// ---------------- Clases por etiqueta (HTMLDivElement…), sombra (shadow DOM) y elementos personalizados ----------------
for (const k of ['querySelector', 'querySelectorAll', 'getElementsByTagName', 'getElementsByClassName']) if (!Fragment_.prototype[k]) Fragment_.prototype[k] = Element_.prototype[k];
Fragment_.prototype.getElementById = function (id) { return walk(this).find(e => e.getAttribute('id') === String(id)) || null; };
class ShadowRoot_ extends Fragment_ {
  get innerHTML() { return this.childNodes.map(c => ser(c)).join(''); }
  set innerHTML(v) { const old = this.childNodes; for (const c of old) c.parentNode = null; this.childNodes = []; parseInto(this, String(v == null ? '' : v)); touch(); if (moRegs.length && (old.length || this.childNodes.length)) moChild(this, this.childNodes.slice(), old, null, null); if (ceReg.size) ceInserted(this.childNodes); }
  get adoptedStyleSheets() { return this._adopted || (this._adopted = []); } set adoptedStyleSheets(v) { this._adopted = Array.from(v || []); touch(); }
  get activeElement() { return null; } get styleSheets() { return []; }
  getSelection() { return G.getSelection ? G.getSelection() : null; }
}
class HTMLElement_ extends Element_ {
  constructor(name) {
    if (name === undefined) {                                   // new MiElemento() o una mejora (upgrade) de un elemento que ya existe
      if (ceUp) { const el = ceUp; ceUp = null; Object.setPrototypeOf(el, new.target.prototype); return el; }
      const tag = ceByCtor.get(new.target);
      if (!tag) throw new TypeError('Illegal constructor');
      super(tag); this._ce = 1; return;
    }
    super(name);
  }
}
class SVGElement_ extends Element_ { get namespaceURI() { return 'http://www.w3.org/2000/svg'; } get ownerSVGElement() { let n = this.parentNode; while (n && n.localName !== 'svg') n = n.parentNode; return n || null; } getBBox() { const r = this.getBoundingClientRect(); return { x: 0, y: 0, width: r.width, height: r.height }; } getTotalLength() { return 0; } }
const HCLS = { HTMLElement: HTMLElement_ }, mkC = (n, B) => ({ [n]: class extends B {} })[n];
HCLS.HTMLMediaElement = mkC('HTMLMediaElement', HTMLElement_);
const TAGN = { div: 'Div', span: 'Span', a: 'Anchor', img: 'Image', input: 'Input', button: 'Button', form: 'Form', script: 'Script', iframe: 'IFrame', template: 'Template', canvas: 'Canvas', select: 'Select', textarea: 'TextArea', link: 'Link', style: 'Style', meta: 'Meta', body: 'Body', head: 'Head', html: 'Html', ul: 'UList', ol: 'OList', li: 'LI', p: 'Paragraph', table: 'Table', label: 'Label', option: 'Option', h1: 'Heading', h2: 'Heading', h3: 'Heading', h4: 'Heading', h5: 'Heading', h6: 'Heading', slot: 'Slot', picture: 'Picture', source: 'Source', tr: 'TableRow', td: 'TableCell', th: 'TableCell', thead: 'TableSection', tbody: 'TableSection', tfoot: 'TableSection', caption: 'TableCaption', col: 'TableCol', colgroup: 'TableCol', hr: 'HR', br: 'BR', pre: 'Pre', blockquote: 'Quote', q: 'Quote', dialog: 'Dialog', details: 'Details', fieldset: 'FieldSet', legend: 'Legend', dl: 'DList', progress: 'Progress', output: 'Output', data: 'Data', time: 'Time', map: 'Map', area: 'Area', object: 'Object', embed: 'Embed', track: 'Track', ins: 'Mod', del: 'Mod', title: 'Title', base: 'Base', menu: 'Menu', optgroup: 'OptGroup', datalist: 'DataList', meter: 'Meter', param: 'Param', frame: 'Frame', frameset: 'FrameSet', marquee: 'Marquee', font: 'Font', dir: 'Directory', video: 'Video', audio: 'Audio' };
for (const t in TAGN) { const n = 'HTML' + TAGN[t] + 'Element'; if (!HCLS[n]) HCLS[n] = mkC(n, t === 'video' || t === 'audio' ? HCLS.HTMLMediaElement : HTMLElement_); TAGP[t] = HCLS[n].prototype; }
for (const t of ['section', 'article', 'nav', 'header', 'footer', 'main', 'aside', 'b', 'i', 'u', 's', 'em', 'strong', 'small', 'abbr', 'code', 'kbd', 'samp', 'var', 'sub', 'sup', 'mark', 'cite', 'dfn', 'figure', 'figcaption', 'address', 'summary', 'noscript', 'bdi', 'bdo', 'rp', 'rt', 'ruby', 'wbr', 'center', 'big', 'tt', 'search', 'hgroup', 'nobr', 'acronym', 'strike']) TAGP[t] = HTMLElement_.prototype;
HCLS.HTMLUnknownElement = mkC('HTMLUnknownElement', HTMLElement_);
const SCLS = { SVGElement: SVGElement_ }; SCLS.SVGGraphicsElement = mkC('SVGGraphicsElement', SVGElement_); SCLS.SVGGeometryElement = mkC('SVGGeometryElement', SCLS.SVGGraphicsElement);
const SVGN = { svg: ['SVG', 'G'], g: ['G', 'G'], path: ['Path', 'Geo'], use: ['Use', 'G'], image: ['Image', 'G'], text: ['Text', 'G'], tspan: ['TSpan', 'G'], rect: ['Rect', 'Geo'], circle: ['Circle', 'Geo'], ellipse: ['Ellipse', 'Geo'], line: ['Line', 'Geo'], polyline: ['Polyline', 'Geo'], polygon: ['Polygon', 'Geo'], defs: ['Defs', 'G'], symbol: ['Symbol', 'E'], lineargradient: ['LinearGradient', 'E'], radialgradient: ['RadialGradient', 'E'], stop: ['Stop', 'E'], clippath: ['ClipPath', 'E'], mask: ['Mask', 'E'], pattern: ['Pattern', 'E'], filter: ['Filter', 'E'], title: ['Title', 'E'], desc: ['Desc', 'E'], foreignobject: ['ForeignObject', 'G'], marker: ['Marker', 'E'], animate: ['Animate', 'E'], style: ['Style', 'E'] };
const SVGP = Object.create(null);
for (const t in SVGN) { const [nm, b] = SVGN[t], n = 'SVG' + nm + 'Element'; if (!SCLS[n]) SCLS[n] = mkC(n, b === 'Geo' ? SCLS.SVGGeometryElement : b === 'G' ? SCLS.SVGGraphicsElement : SVGElement_); SVGP[t] = SCLS[n].prototype; if (!TAGP[t]) TAGP[t] = SVGP[t]; }
// <canvas>: contexto 2D de verdad (canvas.c pinta; aquí el estado, los estilos y la API de Chrome)
class ImageData_ { constructor(a, b, c) { if (a instanceof Uint8ClampedArray) { this.data = a; this.width = b; this.height = c || a.length / 4 / b; } else { this.width = a | 0; this.height = b | 0; this.data = new Uint8ClampedArray(Math.max(0, this.width * this.height * 4)); } this.colorSpace = 'srgb'; } }
const cvCol = new Map();
function cvParse(s) {                                                    // color CSS → ARGB (o -1)
  s = String(s).trim(); let v = cvCol.get(s); if (v !== undefined) return v;
  v = B.cv_color ? B.cv_color(s) : -1; if (cvCol.size > 500) cvCol.clear(); cvCol.set(s, v); return v;
}
function cvColStr(v) {                                                   // como lo devuelve Chrome
  const a = (v >>> 24) & 255, r = (v >>> 16) & 255, g = (v >>> 8) & 255, b = v & 255;
  if (a === 255) return '#' + [r, g, b].map(x => x.toString(16).padStart(2, '0')).join('');
  let al = String(Math.round(a / 255 * 1000) / 1000); if (al === '0') al = '0';
  return 'rgba(' + r + ', ' + g + ', ' + b + ', ' + al + ')';
}
class CanvasGradient_ { constructor(id) { this._g = id; } addColorStop(o, c) { o = +o; if (!(o >= 0 && o <= 1)) throw new DOMException_('offset out of range', 'IndexSizeError'); const v = cvParse(c); if (v === -1) throw new SyntaxError('Invalid color'); B.cv_stop(this._g, o, v); } }
class CanvasPattern_ { constructor(src, rep) { this._src = src; this._rep = rep; } setTransform() {} }
const CV_OPS = { 'source-over': 0, copy: 1, 'destination-out': 2, lighter: 3, 'destination-over': 4, 'source-atop': 5, 'source-in': 6, 'destination-in': 7, xor: 8, clear: 9 };
const CV_BASE = { alphabetic: 0, top: 1, middle: 2, bottom: 3, ideographic: 3, hanging: 4 };
function cvFont(f) {                                                     // «bold 12px Arial» → [px, negrita, cursiva, familia]
  const m = /(?:^|\s)(\d*\.?\d+)(px|pt|em|rem|%)?(?:\s*\/\s*[^\s]+)?\s+(.+)$/.exec(f); if (!m) return null;
  let px = +m[1]; const u = m[2] || 'px'; if (u === 'pt') px = px * 4 / 3; else if (u === 'em' || u === 'rem') px *= 16; else if (u === '%') px = px * 16 / 100;
  const pre = f.slice(0, m.index).toLowerCase(), fam = m[3].toLowerCase();
  const wm = /\b([1-9]00)\b/.exec(pre);
  const bold = /\bbold(er)?\b/.test(pre) || (wm && +wm[1] >= 600) ? 1 : 0, ital = /\b(italic|oblique)\b/.test(pre) ? 1 : 0;
  const fi = /mono|courier|consol|menlo/.test(fam) ? 2 : (/serif|times|georgia/.test(fam) && !/sans/.test(fam)) ? 1 : 0;
  return [px, bold, ital, fi];
}
function cvSrc(img) {                                                    // fuente de drawImage → número de lienzo o URL
  if (!img) return null;
  if (img._bmp) return cvSrc(img._bmp);
  if (img._cvid !== undefined) return img._cvid;
  if (img instanceof ImageData_) return null;
  if (img.localName === 'img') { const s = img.currentSrc || img.src; return s ? String(s) : null; }
  if (img.localName === 'canvas' || img instanceof OffscreenCanvas_) { cvEnsure(img); return img._cvid; }
  if (img.localName === 'image' && img.getAttribute) { const h = img.getAttribute('href') || img.getAttribute('xlink:href'); return h ? absURL(h) : null; }
  return null;
}
function cvEnsure(el) { if (el._cvid === undefined) { el._cvid = B.cv_new(el.width, el.height); if (el.setAttribute && el.localName === 'canvas') el.setAttribute('data-bcv', String(el._cvid)); } return el._cvid; }
const CV_DEF = { fillStyle: '#000000', strokeStyle: '#000000', lineWidth: 1, font: '10px sans-serif', globalAlpha: 1, globalCompositeOperation: 'source-over', textAlign: 'start', textBaseline: 'alphabetic', direction: 'ltr', lineCap: 'butt', lineJoin: 'miter', miterLimit: 10, lineDashOffset: 0, shadowBlur: 0, shadowColor: 'rgba(0, 0, 0, 0)', shadowOffsetX: 0, shadowOffsetY: 0, imageSmoothingEnabled: true, imageSmoothingQuality: 'low', filter: 'none', letterSpacing: '0px', wordSpacing: '0px', fontKerning: 'auto', fontStretch: 'normal', fontVariantCaps: 'normal', textRendering: 'auto' };
class CanvasRenderingContext2D_ {
  constructor(c) { this.canvas = c; this._id = cvEnsure(c); this._reset(); }
  _reset() { this._s = { ...CV_DEF, _m: [1, 0, 0, 1, 0, 0], _fc: 0xFF000000, _fg: -1, _sc: 0xFF000000, _sg: -1, _f: [10, 0, 0, 0], _dash: [] }; this._st = []; }
  _tf() { const m = this._s._m; B.cv_tf(this._id, m[0], m[1], m[2], m[3], m[4], m[5]); }
  _dashSend() { B.cv_dash(this._id, this._s.lineDashOffset, ...this._s._dash); }
  _paint(fill) { const s = this._s; return fill ? [s._fc, s._fg] : [s._sc, s._sg]; }
  get fillStyle() { return this._s.fillStyle; } set fillStyle(v) { this._style(v, 'f'); }
  get strokeStyle() { return this._s.strokeStyle; } set strokeStyle(v) { this._style(v, 's'); }
  _style(v, k) {
    const s = this._s, nm = k === 'f' ? 'fillStyle' : 'strokeStyle';
    if (v instanceof CanvasGradient_) { s[nm] = v; s['_' + k + 'g'] = v._g; return; }
    if (v instanceof CanvasPattern_) { s[nm] = v; s['_' + k + 'g'] = -1; s['_' + k + 'c'] = 0x00000000; s['_' + k + 'p'] = v; return; }
    const c = cvParse(v); if (c === -1) return;
    s[nm] = cvColStr(c); s['_' + k + 'c'] = c; s['_' + k + 'g'] = -1; s['_' + k + 'p'] = null;
  }
  get font() { return this._s.font; } set font(v) { const f = cvFont(String(v)); if (f) { this._s.font = String(v); this._s._f = f; } }
  get lineWidth() { return this._s.lineWidth; } set lineWidth(v) { v = +v; if (v > 0 && isFinite(v)) this._s.lineWidth = v; }
  get miterLimit() { return this._s.miterLimit; } set miterLimit(v) { v = +v; if (v > 0 && isFinite(v)) this._s.miterLimit = v; }
  get globalAlpha() { return this._s.globalAlpha; } set globalAlpha(v) { v = +v; if (v >= 0 && v <= 1) this._s.globalAlpha = v; }
  get lineDashOffset() { return this._s.lineDashOffset; } set lineDashOffset(v) { v = +v; if (isFinite(v)) { this._s.lineDashOffset = v; this._dashSend(); } }
  get globalCompositeOperation() { return this._s.globalCompositeOperation; } set globalCompositeOperation(v) { v = String(v); if (v in CV_OPS || /^(multiply|screen|overlay|darken|lighten|color-dodge|color-burn|hard-light|soft-light|difference|exclusion|hue|saturation|color|luminosity|source-out|destination-atop)$/.test(v)) this._s.globalCompositeOperation = v; }
  _op() { return CV_OPS[this._s.globalCompositeOperation] || 0; }
  save() { this._st.push({ ...this._s, _m: this._s._m.slice(), _dash: this._s._dash.slice() }); B.cv_save(this._id); }
  restore() { const o = this._st.pop(); if (!o) return; this._s = o; B.cv_restore(this._id); this._tf(); this._dashSend(); }
  reset() { B.cv_size(this._id, this.canvas.width, this.canvas.height); this._reset(); }
  // transformaciones
  _mul(a, b, c, d, e, f) { const m = this._s._m; this._s._m = [m[0] * a + m[2] * b, m[1] * a + m[3] * b, m[0] * c + m[2] * d, m[1] * c + m[3] * d, m[0] * e + m[2] * f + m[4], m[1] * e + m[3] * f + m[5]]; this._tf(); }
  scale(x, y) { if (isFinite(x) && isFinite(y)) this._mul(+x, 0, 0, +y, 0, 0); }
  rotate(a) { if (isFinite(a)) { const c = Math.cos(a), s = Math.sin(a); this._mul(c, s, -s, c, 0, 0); } }
  translate(x, y) { if (isFinite(x) && isFinite(y)) this._mul(1, 0, 0, 1, +x, +y); }
  transform(a, b, c, d, e, f) { if ([a, b, c, d, e, f].every(isFinite)) this._mul(+a, +b, +c, +d, +e, +f); }
  setTransform(a, b, c, d, e, f) {
    if (a && typeof a === 'object') { const o = a; a = o.a ?? o.m11 ?? 1; b = o.b ?? o.m12 ?? 0; c = o.c ?? o.m21 ?? 0; d = o.d ?? o.m22 ?? 1; e = o.e ?? o.m41 ?? 0; f = o.f ?? o.m42 ?? 0; }
    else if (a === undefined) { a = 1; b = 0; c = 0; d = 1; e = 0; f = 0; }
    if ([a, b, c, d, e, f].every(isFinite)) { this._s._m = [+a, +b, +c, +d, +e, +f]; this._tf(); }
  }
  resetTransform() { this._s._m = [1, 0, 0, 1, 0, 0]; this._tf(); }
  getTransform() { const [a, b, c, d, e, f] = this._s._m; return G.DOMMatrix ? new G.DOMMatrix([a, b, c, d, e, f]) : { a, b, c, d, e, f, m11: a, m12: b, m21: c, m22: d, m41: e, m42: f, is2D: true, isIdentity: a === 1 && !b && !c && d === 1 && !e && !f }; }
  // trazados
  beginPath() { B.cv_path(this._id, 0); } closePath() { B.cv_path(this._id, 3); }
  moveTo(x, y) { B.cv_path(this._id, 1, x, y); } lineTo(x, y) { B.cv_path(this._id, 2, x, y); }
  quadraticCurveTo(a, b, x, y) { B.cv_path(this._id, 4, a, b, x, y); } bezierCurveTo(a, b, c, d, x, y) { B.cv_path(this._id, 5, a, b, c, d, x, y); }
  arc(x, y, r, a0, a1, ccw) { if (r < 0) throw new DOMException_('negative radius', 'IndexSizeError'); B.cv_path(this._id, 6, x, y, r, r, 0, a0, a1, ccw ? 1 : 0); }
  ellipse(x, y, rx, ry, rot, a0, a1, ccw) { if (rx < 0 || ry < 0) throw new DOMException_('negative radius', 'IndexSizeError'); B.cv_path(this._id, 6, x, y, rx, ry, rot, a0, a1, ccw ? 1 : 0); }
  arcTo(x1, y1, x2, y2, r) { if (r < 0) throw new DOMException_('negative radius', 'IndexSizeError'); B.cv_path(this._id, 8, x1, y1, x2, y2, r); }
  rect(x, y, w, h) { B.cv_path(this._id, 7, x, y, w, h); }
  roundRect(x, y, w, h, r) { cvRoundRect(this, x, y, w, h, r); }
  _usePath(p) { if (p instanceof Path2D_) { B.cv_path(this._id, 0); p._replay(this); } }
  fill(a, b) { const rule = a instanceof Path2D_ ? b : a; if (a instanceof Path2D_) this._usePath(a); const s = this._s; B.cv_fill(this._id, s._fc, s._fg, s.globalAlpha, this._op(), rule === 'evenodd' ? 1 : 0); }
  stroke(p) { if (p instanceof Path2D_) this._usePath(p); const s = this._s; B.cv_stroke(this._id, s._sc, s._sg, s.globalAlpha, this._op(), s.lineWidth, s.lineCap === 'round' ? 1 : s.lineCap === 'square' ? 2 : 0, s.lineJoin === 'round' ? 1 : s.lineJoin === 'bevel' ? 2 : 0, s.miterLimit); }
  clip(a, b) { const rule = a instanceof Path2D_ ? b : a; if (a instanceof Path2D_) this._usePath(a); B.cv_clip(this._id, rule === 'evenodd' ? 1 : 0); }
  isPointInPath(a, b, c, d) { if (a instanceof Path2D_) { this._usePath(a); return B.cv_inpath(this._id, +b, +c, d === 'evenodd' ? 1 : 0); } return B.cv_inpath(this._id, +a, +b, c === 'evenodd' ? 1 : 0); }
  isPointInStroke() { return false; }
  fillRect(x, y, w, h) { const s = this._s; B.cv_rect(this._id, 0, x, y, w, h, s._fc, s._fg, s.globalAlpha, this._op(), 0, 0); }
  strokeRect(x, y, w, h) { const s = this._s; B.cv_rect(this._id, 1, x, y, w, h, s._sc, s._sg, s.globalAlpha, this._op(), s.lineWidth, s.lineJoin === 'round' ? 1 : s.lineJoin === 'bevel' ? 2 : 0); }
  clearRect(x, y, w, h) { B.cv_rect(this._id, 2, x, y, w, h, 0, -1, 1, 0, 0, 0); }
  setLineDash(a) { a = Array.from(a || [], Number); if (a.some(v => !(v >= 0) || !isFinite(v))) return; if (a.length % 2) a = a.concat(a); this._s._dash = a; this._dashSend(); }
  getLineDash() { return this._s._dash.slice(); }
  // texto
  _text(t, x, y, mw, fill) {
    const s = this._s, f = s._f, al = s.textAlign, rtl = s.direction === 'rtl';
    const a = al === 'center' ? 1 : (al === 'right' || (al === 'end' && !rtl) || (al === 'start' && rtl)) ? 2 : 0;
    const [c, g] = this._paint(fill);
    B.cv_text(this._id, String(t).replace(/[\t\n\f\r]/g, ' '), +x, +y, f[0], f[1], f[2], f[3], a, CV_BASE[s.textBaseline] || 0, c, g, s.globalAlpha, this._op(), mw === undefined ? 0 : +mw, parseFloat(s.letterSpacing) || 0);
  }
  fillText(t, x, y, mw) { this._text(t, x, y, mw, true); } strokeText(t, x, y, mw) { this._text(t, x, y, mw, false); }
  measureText(t) {
    const f = this._s._f, r = B.cv_measure(String(t), f[0], f[1], f[2], f[3], parseFloat(this._s.letterSpacing) || 0), w = r[0], asc = r[1], desc = r[2];
    const al = this._s.textAlign, left = al === 'center' ? w / 2 : (al === 'right' || al === 'end') ? w : 0;
    return { width: w, actualBoundingBoxLeft: left, actualBoundingBoxRight: w - left, actualBoundingBoxAscent: asc * 0.9, actualBoundingBoxDescent: desc * 0.6, fontBoundingBoxAscent: asc, fontBoundingBoxDescent: desc, emHeightAscent: f[0] * 0.8, emHeightDescent: f[0] * 0.2, alphabeticBaseline: 0, hangingBaseline: asc * 0.8, ideographicBaseline: -desc };
  }
  // imágenes y píxeles
  drawImage(img, ...a) {
    const src = cvSrc(img); if (src === null || src === undefined) return;
    const s = this._s, sm = s.imageSmoothingEnabled ? 1 : 0;
    if (a.length === 2) B.cv_img(this._id, src, 0, 0, 0, 0, +a[0], +a[1], -1e300, 0, s.globalAlpha, this._op(), sm);
    else if (a.length === 4) B.cv_img(this._id, src, 0, 0, 0, 0, +a[0], +a[1], +a[2], +a[3], s.globalAlpha, this._op(), sm);
    else if (a.length >= 8) B.cv_img(this._id, src, +a[0], +a[1], +a[2], +a[3], +a[4], +a[5], +a[6], +a[7], s.globalAlpha, this._op(), sm);
  }
  getImageData(x, y, w, h) {
    x |= 0; y |= 0; w |= 0; h |= 0; if (!w || !h) throw new DOMException_('zero size', 'IndexSizeError');
    if (w < 0) { x += w; w = -w; } if (h < 0) { y += h; h = -h; }
    const ab = B.cv_get(this._id, x, y, w, h); return new ImageData_(ab ? new Uint8ClampedArray(ab) : new Uint8ClampedArray(w * h * 4), w, h);
  }
  putImageData(d, dx, dy, x0, y0, w, h) {
    if (!d || !d.data) return; let buf = d.data.buffer; if (d.data.byteOffset || d.data.byteLength !== buf.byteLength) buf = d.data.slice().buffer;
    if (x0 === undefined) { x0 = 0; y0 = 0; w = d.width; h = d.height; }
    if (w < 0) { x0 += w; w = -w; } if (h < 0) { y0 += h; h = -h; }
    B.cv_put(this._id, buf, d.width, d.height, dx | 0, dy | 0, x0 | 0, y0 | 0, (x0 + w) | 0, (y0 + h) | 0);
  }
  createImageData(w, h) { return w instanceof ImageData_ ? new ImageData_(w.width, w.height) : new ImageData_(Math.abs(w | 0), Math.abs(h | 0)); }
  createLinearGradient(x0, y0, x1, y1) { return new CanvasGradient_(B.cv_grad(0, +x0, +y0, 0, +x1, +y1, 0)); }
  createRadialGradient(x0, y0, r0, x1, y1, r1) { if (r0 < 0 || r1 < 0) throw new DOMException_('negative radius', 'IndexSizeError'); return new CanvasGradient_(B.cv_grad(1, +x0, +y0, +r0, +x1, +y1, +r1)); }
  createConicGradient(a, x, y) { return new CanvasGradient_(B.cv_grad(2, +x, +y, 0, +a, 0, 0)); }
  createPattern(img, rep) { return new CanvasPattern_(img, rep); }
  getContextAttributes() { return { alpha: true, colorSpace: 'srgb', desynchronized: false, willReadFrequently: false }; } isContextLost() { return false; }
  drawFocusIfNeeded() {} scrollPathIntoView() {}
}
for (const k in CV_DEF) if (!Object.getOwnPropertyDescriptor(CanvasRenderingContext2D_.prototype, k)) Object.defineProperty(CanvasRenderingContext2D_.prototype, k, { get() { return this._s[k]; }, set(v) { this._s[k] = typeof CV_DEF[k] === 'number' ? (isFinite(+v) ? +v : this._s[k]) : typeof CV_DEF[k] === 'boolean' ? !!v : String(v); }, configurable: true });
function cvRoundRect(t, x, y, w, h, r) {
  let rs = r === undefined ? [0] : Array.isArray(r) ? r : [r]; rs = rs.map(v => typeof v === 'object' && v ? (v.x || 0) : +v || 0);
  const [tl, tr, br, bl] = rs.length === 1 ? [rs[0], rs[0], rs[0], rs[0]] : rs.length === 2 ? [rs[0], rs[1], rs[0], rs[1]] : rs.length === 3 ? [rs[0], rs[1], rs[2], rs[1]] : rs;
  t.moveTo(x + tl, y); t.lineTo(x + w - tr, y); t.arcTo(x + w, y, x + w, y + tr, tr); t.lineTo(x + w, y + h - br); t.arcTo(x + w, y + h, x + w - br, y + h, br);
  t.lineTo(x + bl, y + h); t.arcTo(x, y + h, x, y + h - bl, bl); t.lineTo(x, y + tl); t.arcTo(x, y, x + tl, y, tl); t.closePath(); t.moveTo(x, y);
}
const canvasMix = {
  getContext(t) { t = String(t); if (t === '2d') return this._ctx2d || (this._ctx2d = new CanvasRenderingContext2D_(this)); if (t === 'bitmaprenderer') return { canvas: this, transferFromImageBitmap() {} }; return null; },
  _png() { cvEnsure(this); const ab = B.cv_png(this._cvid); return ab ? new Uint8Array(ab) : new Uint8Array(0); },
  toDataURL() { if (!this.width || !this.height) return 'data:,'; const b = this._png(); let s = ''; for (let i = 0; i < b.length; i += 8192) s += String.fromCharCode.apply(null, b.subarray(i, i + 8192)); return 'data:image/png;base64,' + G.btoa(s); },
  toBlob(cb, type) { const b = new Blob_([this._png()], { type: 'image/png' }); setTimeout(() => cb(b), 0); },
  captureStream() { return { getTracks: () => [], getVideoTracks: () => [], getAudioTracks: () => [] }; }, transferControlToOffscreen() { return new OffscreenCanvas_(this.width, this.height); },
};
function atobB(s) { return G.atob ? G.atob(s) : ''; }
class OffscreenCanvas_ extends EventTarget_ {
  constructor(w, h) { super(); this._w = w | 0; this._h = h | 0; }
  get width() { return this._w; } set width(v) { this._w = v | 0; if (this._cvid !== undefined) { B.cv_size(this._cvid, this._w, this._h); if (this._ctx2d) this._ctx2d._reset(); } }
  get height() { return this._h; } set height(v) { this._h = v | 0; if (this._cvid !== undefined) { B.cv_size(this._cvid, this._w, this._h); if (this._ctx2d) this._ctx2d._reset(); } }
  getContext(t) { return canvasMix.getContext.call(this, t); }
  convertToBlob() { return Promise.resolve(new Blob_([canvasMix._png.call(this)], { type: 'image/png' })); }
  transferToImageBitmap() { const c = new OffscreenCanvas_(this._w, this._h); c.getContext('2d').drawImage(this, 0, 0); return { width: this._w, height: this._h, _bmp: c, close() {} }; }
}
Object.assign(HCLS.HTMLCanvasElement.prototype, canvasMix);
for (const k of ['width', 'height']) Object.defineProperty(HCLS.HTMLCanvasElement.prototype, k, { get() { const v = parseInt(this.getAttribute(k)); return isNaN(v) || v < 0 ? (k === 'width' ? 300 : 150) : v; }, set(v) { this.setAttribute(k, String(Math.max(0, v | 0))); if (this._cvid !== undefined) { B.cv_size(this._cvid, this.width, this.height); if (this._ctx2d) this._ctx2d._reset(); } }, configurable: true });
// customElements: registro, mejora (upgrade) y connected/disconnected/attributeChanged
const ceReg = new Map(), ceByCtor = new Map(), ceWait = new Map();
function ceUpgrade(el) {
  const C = ceReg.get(el.localName); if (!C || el._ce) return;
  el._ce = 1; ceUp = el;
  try { new C(); } catch (e) { report(e); } finally { ceUp = null; }
  if (C._obs && C._obs.length && typeof el.attributeChangedCallback === 'function') for (const a of el._attrs.slice()) if (C._obs.includes(a[0])) try { el.attributeChangedCallback(a[0], null, a[1]); } catch (e) { report(e); }
  if (el.isConnected) ceConn(el);
}
function ceConn(el) { if (el._ceC) return; el._ceC = 1; if (typeof el.connectedCallback === 'function') try { el.connectedCallback(); } catch (e) { report(e); } }
function ceDisc(el) { if (!el._ceC) return; el._ceC = 0; if (typeof el.disconnectedCallback === 'function') try { el.disconnectedCallback(); } catch (e) { report(e); } }
function ceTree(n, f) { if (n.nodeType === 1) f(n); const kids = n.childNodes || []; for (const c of kids.slice()) ceTree(c, f); if (n._shadow) ceTree(n._shadow, f); }
function ceInserted(list) { for (const n of list) { if (!n || (n.nodeType !== 1 && n.nodeType !== 11) || !n.isConnected) continue; ceTree(n, e => { if (!e._ce && ceReg.has(e.localName)) ceUpgrade(e); else if (e._ce) ceConn(e); }); } }
function ceRemoved(n) { if (n && n.nodeType === 1) ceTree(n, e => { if (e._ce) ceDisc(e); }); }
function ceAttr(el, name, old, v) { const C = el._ce && ceReg.get(el.localName); if (C && C._obs && C._obs.includes(name) && typeof el.attributeChangedCallback === 'function') try { el.attributeChangedCallback(name, old, v); } catch (e) { report(e); } }
const customElements_ = {
  define(name, C, opt) {
    name = String(name);
    if (!/^[a-z][^A-Z\s]*-[^A-Z\s]*$/.test(name)) throw new DOMException_("Failed to execute 'define' on 'CustomElementRegistry': \"" + name + "\" is not a valid custom element name", 'SyntaxError');
    if (ceReg.has(name)) throw new DOMException_("Failed to execute 'define' on 'CustomElementRegistry': the name \"" + name + "\" has already been used with this registry", 'NotSupportedError');
    if (typeof C !== 'function') throw new TypeError("Failed to execute 'define' on 'CustomElementRegistry': The provided value is not of type 'Function'.");
    let obs = []; try { const o = C.observedAttributes; if (o) obs = Array.from(o, String); } catch (e) {}
    C._obs = obs; ceReg.set(name, C); ceByCtor.set(C, name);
    if (document) ceTree(document, e => { if (e.localName === name && !e._ce) ceUpgrade(e); });
    const w = ceWait.get(name); if (w) { ceWait.delete(name); w.r(C); }
  },
  get(n) { return ceReg.get(String(n)); },
  getName(C) { return ceByCtor.get(C) || null; },
  whenDefined(n) { n = String(n); if (ceReg.has(n)) return Promise.resolve(ceReg.get(n)); let w = ceWait.get(n); if (!w) { let r; const p = new Promise(x => { r = x; }); w = { p, r }; ceWait.set(n, w); } return w.p; },
  upgrade(root) { ceTree(root, e => { if (!e._ce && ceReg.has(e.localName)) ceUpgrade(e); }); },
};
Object.defineProperty(Element_.prototype, 'htmlFor', { get() { return this.getAttribute('for') || ''; }, set(v) { this.setAttribute('for', v); } });
for (const ev of ['click', 'load', 'error', 'change', 'input', 'submit', 'keydown', 'keyup', 'mouseover', 'mouseout', 'focus', 'blur', 'scroll', 'resize', 'mousedown', 'mouseup', 'touchstart']) {
  const d = { get() { return this['_on' + ev] || null; }, set(f) { this['_on' + ev] = f; if (ev === 'click' || ev === 'mousedown' || ev === 'touchstart') this._clickable && this._clickable(); if (ev === 'load' && f && this.localName === 'img') imgLoadSoon(this); }, configurable: true };
  Object.defineProperty(EventTarget_.prototype, 'on' + ev, d);
}
function nodeList(a) { a.item = i => a[i] || null; return a; }
function walk(root) { const out = []; const st = [...root.childNodes].reverse(); while (st.length) { const n = st.pop(); if (n.nodeType === 1) { out.push(n); for (let i = n.childNodes.length - 1; i >= 0; i--) st.push(n.childNodes[i]); } else if (n.nodeType === 11) for (let i = n.childNodes.length - 1; i >= 0; i--) st.push(n.childNodes[i]); } return out; }

// ---------------- Selectores CSS ----------------
const selCache = new Map();
function parseSel(s) {
  s = String(s).trim(); if (selCache.has(s)) return selCache.get(s);
  const groups = []; let cur = [], comp = null, i = 0, comb = ' ';
  const newComp = () => { comp = { tag: null, id: null, cls: [], attrs: [], pseudo: [], comb }; cur.push(comp); comb = ' '; };
  const ident = () => { let r = ''; while (i < s.length && /[\w\- -￿\\]/.test(s[i])) { if (s[i] === '\\') i++; r += s[i++]; } return r; };
  while (i < s.length) {
    const c = s[i];
    if (c === ',') { groups.push(cur); cur = []; comp = null; comb = ' '; i++; continue; }
    if (c === ' ' || c === '\n' || c === '\t') { i++; if (comp) { comp = null; } continue; }
    if (c === '>' || c === '+' || c === '~') { comb = c; comp = null; i++; continue; }
    if (!comp) newComp();
    if (c === '#') { i++; comp.id = ident(); }
    else if (c === '.') { i++; comp.cls.push(ident()); }
    else if (c === '*') { i++; }
    else if (c === '[') {
      i++; let j = s.indexOf(']', i); if (j < 0) j = s.length; const body = s.slice(i, j); i = j + 1;
      const m = body.match(/^\s*([\w\-:]+)\s*(?:([~|^$*]?=)\s*(?:"([^"]*)"|'([^']*)'|([^\s\]]*)))?\s*(i)?\s*$/);
      if (m) comp.attrs.push({ n: m[1].toLowerCase(), op: m[2], v: m[3] ?? m[4] ?? m[5] });
    } else if (c === ':') {
      i++; if (s[i] === ':') i++; const name = ident().toLowerCase(); let arg = null;
      if (s[i] === '(') { let d = 1, j = i + 1; while (j < s.length && d) { if (s[j] === '(') d++; else if (s[j] === ')') d--; j++; } arg = s.slice(i + 1, j - 1); i = j; }
      comp.pseudo.push({ name, arg });
    } else comp.tag = ident().toLowerCase() || (i++, null);
  }
  groups.push(cur);
  const r = groups.filter(g => g.length);
  selCache.set(s, r); return r;
}
function matchComp(e, c) {
  if (c.tag && e.localName !== c.tag) return false;
  if (c.id && e.getAttribute('id') !== c.id) return false;
  if (c.cls.length) { const l = (e.getAttribute('class') || '').split(/\s+/); for (const x of c.cls) if (!l.includes(x)) return false; }
  for (const a of c.attrs) {
    const v = e.getAttribute(a.n); if (v === null) return false; if (!a.op) continue;
    const w = a.v || '';
    if (a.op === '=' && v !== w) return false; if (a.op === '^=' && !v.startsWith(w)) return false; if (a.op === '$=' && !v.endsWith(w)) return false;
    if (a.op === '*=' && v.indexOf(w) < 0) return false; if (a.op === '~=' && !v.split(/\s+/).includes(w)) return false; if (a.op === '|=' && v !== w && !v.startsWith(w + '-')) return false;
  }
  for (const p of c.pseudo) {
    const par = e.parentNode, sib = par ? par.childNodes.filter(n => n.nodeType === 1) : [e], idx = sib.indexOf(e);
    switch (p.name) {
      case 'first-child': if (idx !== 0) return false; break;
      case 'last-child': if (idx !== sib.length - 1) return false; break;
      case 'only-child': if (sib.length !== 1) return false; break;
      case 'nth-child': { const a = p.arg.trim(); const n = idx + 1; if (a === 'odd' ? n % 2 !== 1 : a === 'even' ? n % 2 !== 0 : /^\d+$/.test(a) ? n !== +a : false) return false; break; }
      case 'not': if (parseSel(p.arg).some(g => matchSel(e, g))) return false; break;
      case 'is': case 'where': case 'matches': if (!parseSel(p.arg).some(g => matchSel(e, g))) return false; break;
      case 'has': if (!qsa(e, p.arg, true).length) return false; break;
      case 'checked': if (!e.hasAttribute('checked') && !e.hasAttribute('selected')) return false; break;
      case 'disabled': if (!e.hasAttribute('disabled')) return false; break;
      case 'empty': if (e.childNodes.length) return false; break;
      case 'root': if (e !== document.documentElement) return false; break;
      case 'scope': break;
      case 'hover': case 'focus': case 'active': case 'visited': case 'focus-within': case 'focus-visible': return false;
      default: break;
    }
  }
  return true;
}
function matchSel(e, sel, k = sel.length - 1) {
  if (!matchComp(e, sel[k])) return false;
  if (k === 0) return true;
  const comb = sel[k].comb;
  if (comb === '>') { const p = e.parentNode; return !!(p && p.nodeType === 1 && matchSel(p, sel, k - 1)); }
  if (comb === '+') { const p = e.previousElementSibling; return !!(p && matchSel(p, sel, k - 1)); }
  if (comb === '~') { for (let p = e.previousElementSibling; p; p = p.previousElementSibling) if (matchSel(p, sel, k - 1)) return true; return false; }
  for (let p = e.parentNode; p && p.nodeType === 1; p = p.parentNode) if (matchSel(p, sel, k - 1)) return true;
  return false;
}
function qsa(root, s, first) {
  let g; try { g = parseSel(s); } catch (e) { return []; }
  const out = [];
  if (g.length === 1 && g[0].length === 1 && g[0][0].id && !g[0][0].cls.length && !g[0][0].attrs.length && !g[0][0].pseudo.length) {
    const e = walk(root).find(x => x.getAttribute('id') === g[0][0].id); return e && (!g[0][0].tag || e.localName === g[0][0].tag) ? [e] : [];
  }
  for (const e of walk(root)) if (g.some(sel => matchSel(e, sel))) { out.push(e); if (first) break; }
  return out;
}

// ---------------- Analizador de HTML ----------------
const AUTOCLOSE = { p: new Set(['p','div','ul','ol','table','h1','h2','h3','h4','h5','h6','section','article','header','footer','nav','aside','pre','blockquote','form','dl','figure','main','hr','fieldset','address','details']),
  li: new Set(['li']), dt: new Set(['dt','dd']), dd: new Set(['dt','dd']), option: new Set(['option','optgroup']), tr: new Set(['tr','tbody','thead','tfoot']),
  td: new Set(['td','th','tr','tbody','thead','tfoot']), th: new Set(['td','th','tr','tbody','thead','tfoot']), thead: new Set(['tbody','tfoot']), tbody: new Set(['tbody','tfoot']) };
// <link rel=stylesheet|preload|modulepreload> añadido por JS: se descarga y avisa con load/error (webpack y Vite esperan ese aviso)
function linkLoad(ln) {
  if (ln._started || !ln.isConnected) return;
  const rel = (ln.getAttribute('rel') || '').toLowerCase(), href = ln.getAttribute('href');
  if (!href || !/(^|\s)(stylesheet|preload|modulepreload|prefetch)(\s|$)/.test(rel)) return;
  ln._started = true;
  const u = absURL(href);
  if (/modulepreload/.test(rel)) { modDeps(u, null).then(() => ln.dispatchEvent(new Event_('load'))); return; }
  netRequest(u, 'GET').then(r => { const ok = r.status >= 200 && r.status < 300; if (ok && /stylesheet/.test(rel)) ln._css = String(r.body || ''); ln.dispatchEvent(new Event_(ok ? 'load' : 'error')); }, () => ln.dispatchEvent(new Event_('error')));
}
// <script> añadidos por la página (así cargan YouTube y muchas webs sus módulos): se descargan y ejecutan
function newScripts(list) {
  for (const c of list) {
    if (c.nodeType !== 1) continue;
    const links = c.localName === 'link' ? [c] : c.childNodes.length && c.localName !== 'script' ? walk(c).filter(e => e.localName === 'link') : [];
    for (const ln of links) linkLoad(ln);
    const ss = c.localName === 'script' ? [c] : c.childNodes.length ? walk(c).filter(e => e.localName === 'script') : [];
    for (const sc of ss) {
      if (sc._started || !sc.isConnected) continue;
      const t = (sc.getAttribute('type') || '').toLowerCase();
      if (t === 'importmap') { sc._started = true; addImportMap(sc.textContent); continue; }
      if (t && !/javascript|ecmascript|^module$/.test(t)) continue;
      const src = sc.getAttribute('src');
      if (!src && !sc.textContent.trim()) continue;
      sc._started = true;
      if (t === 'module') { const u = src ? absURL(src) : B.url.replace(/#.*$/, '') + '#bega-mod-' + (++modInline); modRun(u, src ? null : sc.textContent).then(() => { if (src) sc.dispatchEvent(new Event_('load')); }, e => { report(e); if (src) sc.dispatchEvent(new Event_('error')); }); continue; }
      const run = code => { const prev = curScript; curScript = sc; try { B.run(code, src ? absURL(src) : B.url.replace(/[?#].*$/, '') + ' (script en línea)'); } catch (e) { if (e instanceof SyntaxError) B.log('Error: ' + e.message + ' en ' + (src || 'script en línea').slice(0, 120) + ' «' + String(code).slice(0, 40) + '»'); else report(e); } curScript = prev; };
      if (src) netRequest(absURL(src), 'GET').then(r => { if (r.status >= 200 && r.status < 300) { run(r.body); sc.dispatchEvent(new Event_('load')); } else sc.dispatchEvent(new Event_('error')); }, () => sc.dispatchEvent(new Event_('error')));
      else run(sc.textContent);
    }
  }
}

// ---------------- Módulos ES (<script type=module>, import, import()) ----------------
// Se descarga el grafo de imports estáticos en paralelo, el código se guarda en C (B.mod_put)
// y QuickJS lo compila como módulo; import() dinámico pasa por __bega_dynimp.
const imap = {}; let modInline = 0; const modDepsP = new Map();
function addImportMap(txt) { try { const j = JSON.parse(txt); if (j && j.imports) for (const k in j.imports) imap[k] = absURL(j.imports[k]); } catch (e) {} }
function modResolve(spec, base) {
  spec = String(spec);
  if (imap[spec]) return imap[spec];
  for (const k in imap) if (k.endsWith('/') && spec.startsWith(k)) return imap[k] + spec.slice(k.length);
  if (!/^[a-z][a-z0-9+.-]*:/i.test(base || '')) base = B.url;
  if (/^[a-z][a-z0-9+.-]*:/i.test(spec)) return spec;
  if (!/^(\.{0,2}\/)/.test(spec)) return spec;               // especificador «desnudo» sin importmap
  try { return new URL_(spec, base.replace(/#.*$/, '')).href; } catch (e) { return spec; }
}
G.__bega_modres = function (base, name) { return modResolve(name, base); };
function modScan(code, url) {
  const out = [], re = /(?:^|[^\w$.])(?:import|export)\s*(?:[\w$*{}\s,]*?from\s*)?(["'])([^"'\n\\]{1,300})\1/g; let m;
  while ((m = re.exec(code))) out.push(modResolve(m[2], url));
  return out;
}
function modDeps(url, src) {          // promesa con las dependencias directas (cada URL se descarga una vez)
  let p = modDepsP.get(url); if (p) return p;
  const get = src != null ? Promise.resolve({ status: 200, body: src }) : netRequest(url, 'GET');
  p = get.then(r => { if (r.status < 200 || r.status >= 300 || typeof r.body !== 'string') return []; B.mod_put(url, r.body); return modScan(r.body, url); }, () => []);
  modDepsP.set(url, p); return p;
}
function modGraph(url, src) {
  return new Promise(res => {
    const seen = new Set(); let pend = 0;
    const visit = (u, s) => { if (seen.has(u)) return; seen.add(u); pend++; modDeps(u, s).then(ds => { for (const d of ds) visit(d); if (--pend === 0) res(); }); };
    visit(url, src);
  });
}
function modRun(url, src) { return modGraph(url, src).then(() => B.mod_load(B.url, url)); }
G.__bega_dynimp = function (base, spec) { const u = modResolve(spec, base); return modGraph(u, null).then(() => B.mod_load(B.url, u)); };

// performance: reloj, marcas y medidas (User Timing), como en Chrome
const perf_ = (() => {
  const ents = [], now = () => B.now() - t0;
  class PerformanceEntry { toJSON() { return { name: this.name, entryType: this.entryType, startTime: this.startTime, duration: this.duration, detail: this.detail }; } }
  class PerformanceMark extends PerformanceEntry { constructor(name, o) { super(); this.name = String(name); this.entryType = 'mark'; this.startTime = o && o.startTime !== undefined ? +o.startTime : now(); this.duration = 0; this.detail = o && o.detail !== undefined ? o.detail : null; } }
  class PerformanceMeasure extends PerformanceEntry {}
  const at = x => { if (x === undefined) return undefined; if (typeof x === 'number') return x; for (let i = ents.length - 1; i >= 0; i--) if (ents[i].entryType === 'mark' && ents[i].name === x) return ents[i].startTime;
    if (x === 'navigationStart' || x === 'fetchStart') return 0; throw new DOMException_("Failed to execute 'measure' on 'Performance': The mark '" + x + "' does not exist.", 'SyntaxError'); };
  const p = {
    now, timeOrigin: Date.now(), timing: { navigationStart: Date.now() }, navigation: { type: 0, redirectCount: 0 },
    mark(name, o) { const m = new PerformanceMark(name, o); ents.push(m); if (ents.length > 2000) ents.splice(0, 500); return m; },
    measure(name, a, b) { const m = new PerformanceMeasure(); m.name = String(name); m.entryType = 'measure'; m.detail = null;
      let s0, e0; if (a && typeof a === 'object') { s0 = a.start !== undefined ? at(a.start) : 0; e0 = a.end !== undefined ? at(a.end) : (a.duration !== undefined ? s0 + a.duration : now()); m.detail = a.detail ?? null; }
      else { s0 = a === undefined ? 0 : at(a); e0 = b === undefined ? now() : at(b); }
      m.startTime = s0; m.duration = e0 - s0; ents.push(m); return m; },
    clearMarks(n) { for (let i = ents.length - 1; i >= 0; i--) if (ents[i].entryType === 'mark' && (n === undefined || ents[i].name === n)) ents.splice(i, 1); },
    clearMeasures(n) { for (let i = ents.length - 1; i >= 0; i--) if (ents[i].entryType === 'measure' && (n === undefined || ents[i].name === n)) ents.splice(i, 1); },
    clearResourceTimings() {}, setResourceTimingBufferSize() {},
    getEntries: () => ents.slice(), getEntriesByType: t => t === 'navigation' ? [{ name: B.url, entryType: 'navigation', startTime: 0, duration: now(), type: 'navigate', domContentLoadedEventEnd: now(), loadEventEnd: now(), toJSON() { return {}; } }] : ents.filter(e => e.entryType === t),
    getEntriesByName: (n, t) => ents.filter(e => e.name === n && (t === undefined || e.entryType === t)),
    toJSON() { return { timeOrigin: this.timeOrigin }; },
    memory: { usedJSHeapSize: 10e6, totalJSHeapSize: 20e6, jsHeapSizeLimit: 2e9 },
    eventCounts: new Map(), addEventListener() {}, removeEventListener() {},
  };
  p.PerformanceEntry = PerformanceEntry; p.PerformanceMark = PerformanceMark; p.PerformanceMeasure = PerformanceMeasure;
  return p;
})();
// window es un Window (Rust/wasm-bindgen y otros lo comprueban con instanceof)
function Window_() { throw new TypeError('Illegal constructor'); }
Window_.prototype = Object.create(EventTarget_.prototype, { constructor: { value: Window_, writable: true, configurable: true }, [Symbol.toStringTag]: { value: 'Window', configurable: true } });
try { if (Object.getPrototypeOf(G) === Object.prototype) Object.setPrototypeOf(G, Window_.prototype); } catch (e) {}
// ---------------- WebAssembly (intérprete propio en C: wasm.c) ----------------
const WA = (() => {
  class CompileError extends Error { constructor(m) { super(m); this.name = 'CompileError'; } }
  class LinkError extends Error { constructor(m) { super(m); this.name = 'LinkError'; } }
  class RuntimeError extends Error { constructor(m) { super(m); this.name = 'RuntimeError'; } }
  const isBuf = b => b instanceof ArrayBuffer || ArrayBuffer.isView(b);
  const fnCache = new Map();
  const wfn = h => { let f = fnCache.get(h); if (!f) { f = B.wa_fn(h); fnCache.set(h, f); } return f; };
  class Module {
    constructor(bytes) {
      if (!isBuf(bytes)) throw new TypeError('WebAssembly.Module(): Argument 0 must be a buffer source');
      const r = B.wa_compile(bytes);
      if (typeof r === 'string') throw new CompileError(r);
      this._h = r; this._d = B.wa_desc(r);
    }
    static exports(m) { return m._d.exports.map(e => ({ name: e.name, kind: e.kind })); }
    static imports(m) { return m._d.imports.map(e => ({ module: e.module, name: e.name, kind: e.kind })); }
    static customSections(m, n) { return B.wa_custom(m._h, String(n)); }
    get [Symbol.toStringTag]() { return 'WebAssembly.Module'; }
  }
  class Memory {
    constructor(d, _h) {
      if (_h !== undefined) { this._h = _h; return; }
      if (!d || typeof d !== 'object') throw new TypeError('WebAssembly.Memory(): Argument 0 must be a memory descriptor');
      const ini = d.initial !== undefined ? +d.initial : +d.minimum;
      if (!(ini >= 0) || ini > 65536) throw new TypeError("WebAssembly.Memory(): Property 'initial' is required");
      if (d.shared) throw new TypeError('WebAssembly.Memory(): la memoria compartida (hilos) no está disponible todavía');
      this._h = B.wa_mem('n', 0, ini | 0, d.maximum === undefined ? -1 : d.maximum | 0);
    }
    get buffer() { return B.wa_mem('b', this._h); }
    grow(n) { return B.wa_mem('g', this._h, n >>> 0); }
    get [Symbol.toStringTag]() { return 'WebAssembly.Memory'; }
  }
  class Table {
    constructor(d, init, _h) {
      if (_h !== undefined) { this._h = _h; this._et = d; return; }
      if (!d || typeof d !== 'object') throw new TypeError('WebAssembly.Table(): Argument 0 must be a table descriptor');
      const et = d.element === 'funcref' ? 'anyfunc' : String(d.element);
      if (et !== 'anyfunc' && et !== 'externref') throw new TypeError("WebAssembly.Table(): Descriptor property 'element' must be a WebAssembly reference type");
      this._et = et; this._h = B.wa_tab('n', 0, (d.initial !== undefined ? d.initial : d.minimum) >>> 0, d.maximum === undefined ? -1 : d.maximum | 0, et);
      if (init !== undefined && init !== null) for (let i = 0; i < this.length; i++) this.set(i, init);
    }
    get length() { return B.wa_tab('l', this._h); }
    get(i) { return B.wa_tab('G', this._h, i >>> 0); }
    set(i, v) { B.wa_tab('S', this._h, i >>> 0, v === undefined ? null : v); }
    grow(n, v) { return B.wa_tab('g', this._h, n >>> 0, v === undefined ? null : v); }
    get [Symbol.toStringTag]() { return 'WebAssembly.Table'; }
  }
  class Global {
    constructor(d, v, _h) {
      if (_h !== undefined) { this._h = _h; return; }
      if (!d || typeof d !== 'object') throw new TypeError('WebAssembly.Global(): Argument 0 must be a global descriptor');
      const t = String(d.value) === 'funcref' ? 'anyfunc' : String(d.value);
      if (v === undefined) v = t === 'i64' ? 0n : (t === 'anyfunc' || t === 'externref') ? null : 0;
      this._h = B.wa_glob('n', t, !!d.mutable, v);
    }
    get value() { return B.wa_glob('G', this._h); } set value(v) { B.wa_glob('S', this._h, v); }
    valueOf() { return this.value; }
    get [Symbol.toStringTag]() { return 'WebAssembly.Global'; }
  }
  class Instance {
    constructor(mod, imports) {
      if (!(mod instanceof Module)) throw new TypeError('WebAssembly.Instance(): Argument 0 must be a WebAssembly.Module');
      const list = mod._d.imports.map((im, i) => {
        if (imports === undefined || imports === null || typeof imports !== 'object') throw new TypeError('WebAssembly.Instance(): Imports argument must be present and must be an object');
        const ns = imports[im.module];
        if (ns === undefined || ns === null || (typeof ns !== 'object' && typeof ns !== 'function')) throw new TypeError('WebAssembly.Instance(): Import #' + i + ' "' + im.module + '": module is not an object or function');
        const v = ns[im.name];
        if (im.kind === 'function') {
          if (typeof v !== 'function') throw new LinkError('WebAssembly.Instance(): Import #' + i + ' "' + im.module + '" "' + im.name + '": function import requires a callable');
          return typeof v.__bega_wf === 'number' ? ['w', v.__bega_wf] : ['f', v];
        }
        if (im.kind === 'memory') { if (!(v instanceof Memory)) throw new LinkError('WebAssembly.Instance(): Import #' + i + ' "' + im.module + '" "' + im.name + '": memory import must be a WebAssembly.Memory object'); return ['m', v._h]; }
        if (im.kind === 'table') { if (!(v instanceof Table)) throw new LinkError('WebAssembly.Instance(): Import #' + i + ' "' + im.module + '" "' + im.name + '": table import requires a WebAssembly.Table'); return ['t', v._h]; }
        if (im.kind === 'global') {
          if (v instanceof Global) return ['g', v._h];
          if (typeof v === 'number' || typeof v === 'bigint' || v === null || typeof v === 'function') return ['g', new Global({ value: im.vt, mutable: false }, v)._h];
          throw new LinkError('WebAssembly.Instance(): Import #' + i + ' "' + im.module + '" "' + im.name + '": global import must be a number, valid Wasm reference, or WebAssembly.Global object');
        }
        throw new LinkError('WebAssembly.Instance(): tipo de importación no admitido');
      });
      const ex = B.wa_inst(mod._h, list);
      const o = Object.create(null);
      for (const [name, kind, h, t2] of ex) {
        if (kind === 'function') o[name] = wfn(h);
        else if (kind === 'memory') o[name] = memObj(h);
        else if (kind === 'table') o[name] = new Table(t2, undefined, h);
        else if (kind === 'global') o[name] = new Global(null, undefined, h);
      }
      this.exports = Object.freeze(o);
    }
    get [Symbol.toStringTag]() { return 'WebAssembly.Instance'; }
  }
  const memObjs = new Map();
  const memObj = h => { let m = memObjs.get(h); if (!m) { m = new Memory(null, h); memObjs.set(h, m); } return m; };
  const later = f => new Promise((res, rej) => setTimeout(() => { try { res(f()); } catch (e) { rej(e); } }, 0));
  const bytesOf = async src => { const r = await src; if (r && typeof r.arrayBuffer === 'function') { if (r.ok === false) throw new TypeError('WebAssembly.compileStreaming(): HTTP status code is not ok'); return r.arrayBuffer(); } if (isBuf(r)) return r; throw new TypeError('WebAssembly.compileStreaming(): Argument 0 must be a Response'); };
  return {
    Module, Instance, Memory, Table, Global, CompileError, LinkError, RuntimeError,
    validate(b) { if (!isBuf(b)) throw new TypeError('WebAssembly.validate(): Argument 0 must be a buffer source'); return typeof B.wa_compile(b) === 'number'; },
    compile(b) { return later(() => new Module(b)); },
    instantiate(src, imports) {
      if (src instanceof Module) return later(() => new Instance(src, imports));
      return later(() => new Module(src)).then(module => ({ module, instance: new Instance(module, imports) }));
    },
    compileStreaming(src) { return bytesOf(src).then(b => new Module(b)); },
    instantiateStreaming(src, imports) { return bytesOf(src).then(b => { const module = new Module(b); return { module, instance: new Instance(module, imports) }; }); },
    get [Symbol.toStringTag]() { return 'WebAssembly'; },
  };
})();
// ---------------- Web Crypto: getRandomValues, randomUUID, subtle.digest (SHA-1/256/384/512) ----------------
class PluginArray_ { get length() { return 0; } item() { return null; } namedItem() { return null; } refresh() {} [Symbol.iterator]() { return [][Symbol.iterator](); } }
class MimeTypeArray_ { get length() { return 0; } item() { return null; } namedItem() { return null; } [Symbol.iterator]() { return [][Symbol.iterator](); } }
function bytesOf(d) {
  if (d instanceof ArrayBuffer) return new Uint8Array(d);
  if (ArrayBuffer.isView(d)) return new Uint8Array(d.buffer, d.byteOffset, d.byteLength);
  throw new TypeError("Failed to execute 'digest' on 'SubtleCrypto': parameter 2 is not of type 'BufferSource'.");
}
function pad64(m, lenBytes, big) {          // relleno MD para bloques de 64 o 128 bytes
  const bs = big ? 128 : 64, ll = big ? 16 : 8;
  const n = Math.ceil((m.length + 1 + ll) / bs) * bs, b = new Uint8Array(n); b.set(m); b[m.length] = 0x80;
  const bits = m.length * 8; const dv = new DataView(b.buffer);
  dv.setUint32(n - 4, bits >>> 0); dv.setUint32(n - 8, Math.floor(bits / 4294967296));
  return b;
}
const K256 = [0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2];
function sha256(m) {
  const b = pad64(m), dv = new DataView(b.buffer), w = new Uint32Array(64);
  let h = [0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19];
  const r = (x, n) => x >>> n | x << 32 - n;
  for (let o = 0; o < b.length; o += 64) {
    for (let i = 0; i < 16; i++) w[i] = dv.getUint32(o + i * 4);
    for (let i = 16; i < 64; i++) { const a = w[i - 15], c = w[i - 2]; w[i] = (w[i - 16] + (r(a, 7) ^ r(a, 18) ^ a >>> 3) + w[i - 7] + (r(c, 17) ^ r(c, 19) ^ c >>> 10)) >>> 0; }
    let [A, B_, C, D, E, F, G_, H] = h;
    for (let i = 0; i < 64; i++) {
      const t1 = (H + (r(E, 6) ^ r(E, 11) ^ r(E, 25)) + (E & F ^ ~E & G_) + K256[i] + w[i]) >>> 0, t2 = ((r(A, 2) ^ r(A, 13) ^ r(A, 22)) + (A & B_ ^ A & C ^ B_ & C)) >>> 0;
      H = G_; G_ = F; F = E; E = D + t1 >>> 0; D = C; C = B_; B_ = A; A = t1 + t2 >>> 0;
    }
    h = h.map((x, i) => x + [A, B_, C, D, E, F, G_, H][i] >>> 0);
  }
  const out = new Uint8Array(32), od = new DataView(out.buffer); h.forEach((x, i) => od.setUint32(i * 4, x)); return out;
}
function sha1(m) {
  const b = pad64(m), dv = new DataView(b.buffer), w = new Uint32Array(80);
  let h = [0x67452301,0xefcdab89,0x98badcfe,0x10325476,0xc3d2e1f0]; const r = (x, n) => x << n | x >>> 32 - n;
  for (let o = 0; o < b.length; o += 64) {
    for (let i = 0; i < 16; i++) w[i] = dv.getUint32(o + i * 4);
    for (let i = 16; i < 80; i++) w[i] = r(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    let [a, b2, c, d, e] = h;
    for (let i = 0; i < 80; i++) {
      const f = i < 20 ? b2 & c | ~b2 & d : i < 40 ? b2 ^ c ^ d : i < 60 ? b2 & c | b2 & d | c & d : b2 ^ c ^ d;
      const k = i < 20 ? 0x5a827999 : i < 40 ? 0x6ed9eba1 : i < 60 ? 0x8f1bbcdc : 0xca62c1d6;
      const t = r(a, 5) + f + e + k + w[i] >>> 0; e = d; d = c; c = r(b2, 30) >>> 0; b2 = a; a = t;
    }
    h = h.map((x, i) => x + [a, b2, c, d, e][i] >>> 0);
  }
  const out = new Uint8Array(20), od = new DataView(out.buffer); h.forEach((x, i) => od.setUint32(i * 4, x)); return out;
}
let K512;
function sha512(m, is384) {
  const M = (1n << 64n) - 1n, r = (x, n) => (x >> n | x << 64n - n) & M;
  if (!K512) K512 = ['428a2f98d728ae22','7137449123ef65cd','b5c0fbcfec4d3b2f','e9b5dba58189dbbc','3956c25bf348b538','59f111f1b605d019','923f82a4af194f9b','ab1c5ed5da6d8118','d807aa98a3030242','12835b0145706fbe','243185be4ee4b28c','550c7dc3d5ffb4e2','72be5d74f27b896f','80deb1fe3b1696b1','9bdc06a725c71235','c19bf174cf692694','e49b69c19ef14ad2','efbe4786384f25e3','0fc19dc68b8cd5b5','240ca1cc77ac9c65','2de92c6f592b0275','4a7484aa6ea6e483','5cb0a9dcbd41fbd4','76f988da831153b5','983e5152ee66dfab','a831c66d2db43210','b00327c898fb213f','bf597fc7beef0ee4','c6e00bf33da88fc2','d5a79147930aa725','06ca6351e003826f','142929670a0e6e70','27b70a8546d22ffc','2e1b21385c26c926','4d2c6dfc5ac42aed','53380d139d95b3df','650a73548baf63de','766a0abb3c77b2a8','81c2c92e47edaee6','92722c851482353b','a2bfe8a14cf10364','a81a664bbc423001','c24b8b70d0f89791','c76c51a30654be30','d192e819d6ef5218','d69906245565a910','f40e35855771202a','106aa07032bbd1b8','19a4c116b8d2d0c8','1e376c085141ab53','2748774cdf8eeb99','34b0bcb5e19b48a8','391c0cb3c5c95a63','4ed8aa4ae3418acb','5b9cca4f7763e373','682e6ff3d6b2b8a3','748f82ee5defb2fc','78a5636f43172f60','84c87814a1f0ab72','8cc702081a6439ec','90befffa23631e28','a4506cebde82bde9','bef9a3f7b2c67915','c67178f2e372532b','ca273eceea26619c','d186b8c721c0c207','eada7dd6cde0eb1e','f57d4f7fee6ed178','06f067aa72176fba','0a637dc5a2c898a6','113f9804bef90dae','1b710b35131c471b','28db77f523047d84','32caab7b40c72493','3c9ebe0a15c9bebc','431d67c49c100d4c','4cc5d4becb3e42b6','597f299cfc657e2a','5fcb6fab3ad6faec','6c44198c4a475817'].map(x => BigInt('0x' + x));
  const b = pad64(m, 0, true), dv = new DataView(b.buffer), w = new Array(80);
  let h = (is384 ? ['cbbb9d5dc1059ed8','629a292a367cd507','9159015a3070dd17','152fecd8f70e5939','67332667ffc00b31','8eb44a8768581511','db0c2e0d64f98fa7','47b5481dbefa4fa4'] : ['6a09e667f3bcc908','bb67ae8584caa73b','3c6ef372fe94f82b','a54ff53a5f1d36f1','510e527fade682d1','9b05688c2b3e6c1f','1f83d9abfb41bd6b','5be0cd19137e2179']).map(x => BigInt('0x' + x));
  for (let o = 0; o < b.length; o += 128) {
    for (let i = 0; i < 16; i++) w[i] = dv.getBigUint64(o + i * 8);
    for (let i = 16; i < 80; i++) { const a = w[i - 15], c = w[i - 2]; w[i] = (w[i - 16] + (r(a, 1n) ^ r(a, 8n) ^ a >> 7n) + w[i - 7] + (r(c, 19n) ^ r(c, 61n) ^ c >> 6n)) & M; }
    let [A, B_, C, D, E, F, G_, H] = h;
    for (let i = 0; i < 80; i++) {
      const t1 = (H + (r(E, 14n) ^ r(E, 18n) ^ r(E, 41n)) + (E & F ^ ~E & M & G_) + K512[i] + w[i]) & M, t2 = ((r(A, 28n) ^ r(A, 34n) ^ r(A, 39n)) + (A & B_ ^ A & C ^ B_ & C)) & M;
      H = G_; G_ = F; F = E; E = D + t1 & M; D = C; C = B_; B_ = A; A = t1 + t2 & M;
    }
    h = h.map((x, i) => x + [A, B_, C, D, E, F, G_, H][i] & M);
  }
  const n = is384 ? 6 : 8, out = new Uint8Array(n * 8), od = new DataView(out.buffer); for (let i = 0; i < n; i++) od.setBigUint64(i * 8, h[i]); return out;
}
const subtle_ = {
  digest(alg, data) {
    try {
      const a = String(typeof alg === 'object' && alg ? alg.name : alg).toUpperCase().replace(/^SHA(\d)/, 'SHA-$1'), m = bytesOf(data);
      const f = { 'SHA-1': sha1, 'SHA-256': sha256, 'SHA-384': x => sha512(x, true), 'SHA-512': x => sha512(x, false) }[a];
      if (!f) return Promise.reject(new DOMException_('Algorithm: Unrecognized name', 'NotSupportedError'));
      return Promise.resolve(f(m).buffer);
    } catch (e) { return Promise.reject(e); }
  },
};
for (const k of ['encrypt','decrypt','sign','verify','generateKey','deriveKey','deriveBits','importKey','exportKey','wrapKey','unwrapKey'])
  subtle_[k] = () => Promise.reject(new DOMException_('Bega todavía no admite crypto.subtle.' + k, 'NotSupportedError'));
const crypto_ = {
  subtle: subtle_,
  getRandomValues(a) {
    if (!ArrayBuffer.isView(a) || a instanceof Float32Array || a instanceof Float64Array) throw new TypeError("Failed to execute 'getRandomValues' on 'Crypto': The provided ArrayBufferView is not an integer array.");
    const u = new Uint8Array(a.buffer, a.byteOffset, a.byteLength); for (let i = 0; i < u.length; i++) u[i] = Math.random() * 256 | 0; return a;
  },
  randomUUID: () => 'xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx'.replace(/[xy]/g, c => { const r = Math.random() * 16 | 0; return (c === 'x' ? r : r & 3 | 8).toString(16); }),
};
function parseInto(root, html, doc) {
  const stack = [root];
  const top = () => stack[stack.length - 1];
  const add = n => { if (n.localName === 'script') n._started = true; n.parentNode = top(); top().childNodes.push(n); };
  let i = 0; const L = html.length;
  while (i < L) {
    const lt = html.indexOf('<', i);
    if (lt < 0) { add(new Text_(decode(html.slice(i)))); break; }
    if (lt > i) add(new Text_(decode(html.slice(i, lt))));
    i = lt;
    if (html.startsWith('<!--', i)) { let e = html.indexOf('-->', i + 4); if (e < 0) e = L; add(new Comment_(html.slice(i + 4, e))); i = e + 3; continue; }
    if (html[i + 1] === '!' || html[i + 1] === '?') { const e = html.indexOf('>', i); i = e < 0 ? L : e + 1; continue; }
    if (html[i + 1] === '/') {
      const e = html.indexOf('>', i); const name = html.slice(i + 2, e < 0 ? L : e).trim().toLowerCase(); i = e < 0 ? L : e + 1;
      for (let k = stack.length - 1; k > 0; k--) if (stack[k].localName === name) { stack.length = k; break; }
      continue;
    }
    if (!/[a-zA-Z]/.test(html[i + 1] || '')) { add(new Text_('<')); i++; continue; }
    // etiqueta de apertura
    let j = i + 1; while (j < L && !/[\s/>]/.test(html[j])) j++;
    const name = html.slice(i + 1, j).toLowerCase();
    const el = new Element_(name);
    let selfClose = false;
    for (;;) {
      while (j < L && /\s/.test(html[j])) j++;
      if (j >= L) break;
      if (html[j] === '>') { j++; break; }
      if (html[j] === '/' && html[j + 1] === '>') { selfClose = true; j += 2; break; }
      if (html[j] === '/') { j++; continue; }
      let k = j; while (k < L && !/[\s=>]/.test(html[k]) && !(html[k] === '/' && html[k + 1] === '>')) k++;
      const an = html.slice(j, k).toLowerCase(); j = k; let av = '';
      while (j < L && /\s/.test(html[j])) j++;
      if (html[j] === '=') {
        j++; while (j < L && /\s/.test(html[j])) j++;
        const q = html[j];
        if (q === '"' || q === "'") { let e = html.indexOf(q, j + 1); if (e < 0) e = L; av = html.slice(j + 1, e); j = e + 1; }
        else { let e = j; while (e < L && !/[\s>]/.test(html[e])) e++; av = html.slice(j, e); j = e; }
      }
      if (an && !el._attrs.some(a => a[0] === an)) el._attrs.push([an, decode(av)]);
    }
    i = j;
    const ac = AUTOCLOSE;
    for (let k = stack.length - 1; k > 0; k--) { const t = stack[k].localName; if (ac[t] && ac[t].has(name)) { stack.length = k; break; } if (t === 'div' || t === 'table' || t === 'ul' || t === 'ol' || t === 'body') break; }
    add(el);
    if (el._attrs.some(a => a[0].startsWith('on'))) el._clickable();
    if (VOID.has(name) || selfClose) continue;
    if (RAWTXT.has(name)) {
      const re = new RegExp('</' + name + '\\s*>', 'ig'); re.lastIndex = i; const m = re.exec(html);
      const end = m ? m.index : L; const txt = html.slice(i, end);
      if (txt) { const t = new Text_(name === 'title' || name === 'textarea' ? decode(txt) : txt); t.parentNode = el; el.childNodes.push(t); }
      i = m ? m.index + m[0].length : L;
      continue;
    }
    stack.push(el);
  }
}
function ser(n, kid) {
  if (n.nodeType === 3) { const p = n.parentNode; return p && p.nodeType === 1 && (p.localName === 'script' || p.localName === 'style') ? n.data : escT(n.data); }
  if (n.nodeType === 8) return '<!--' + String(n.data).replace(/--/g, '- -') + '-->';
  if (n.nodeType !== 1 || typeof n.localName !== 'string') return n.childNodes ? n.childNodes.map(ser).join('') : '';
  if (n.nodeType === 11 || n.nodeType === 9) return n.childNodes.map(ser).join('');
  let s = '<' + n.localName;
  for (const a of n._attrs) s += ' ' + a[0] + '="' + escA(a[1]) + '"';
  if (n._cid) s += ' data-bega-click="' + n._cid + '"';
  if (!n._nid) n._nid = ++nidc; nidMap.set(n._nid, n); s += ' data-bega-n="' + n._nid + '"';
  if (n === fsEl) s += ' data-bega-fs=""';
  if (n.localName === 'input' && n._value !== undefined && !n.hasAttribute('value')) s += ' value="' + escA(n._value) + '"';
  s += '>';
  if (VOID.has(n.localName)) return s;
  if (n.localName === 'style' && n._sheet && n._sheet._mod) return s + n._sheet._text() + '</style>';   // reglas metidas con insertRule
  if (n._adopted && n._adopted.length) s += '<style>' + n._adopted.map(x => x._text ? x._text() : '').join('\n') + '</style>';
  if (n.localName === 'head' && document._adopted && document._adopted.length) s += '<style>' + document._adopted.map(x => x._text ? x._text() : '').join('\n') + '</style>';
  if (n._shadow) { try { s += serShadow(n); } catch (e) {} return s + '</' + n.localName + '>'; }
  for (const c of n.childNodes) { try { s += typeof kid === "function" ? kid(c) : ser(c); } catch (e) {} }
  return s + '</' + n.localName + '>';
}
// Sombra (shadow DOM): se pinta el contenido de la sombra y cada <slot> se rellena con los hijos que le tocan
let slotHost = [];
function serShadow(host) {
  const sh = host._shadow, tag = host.localName;
  let s = '';
  if (sh._adopted && sh._adopted.length) s += '<style>' + hostCSS(sh._adopted.map(x => x._text ? x._text() : '').join('\n'), tag) + '</style>';
  slotHost.push(host);
  try { for (const c of sh.childNodes) s += serIn(c, tag); } finally { slotHost.pop(); }
  return s;
}
function hostCSS(t, tag) {                 // estilos de la sombra: :host -> la etiqueta, y el resto solo dentro de ella
  const out = [];
  for (const r of splitRules(hostCSS0(t, tag))) {
    const b = r.indexOf('{'); if (b < 0) { out.push(r); continue; }
    const sel = r.slice(0, b).trim(), body = r.slice(b);
    if (/^@(media|supports|container|layer)/.test(sel)) { out.push(sel + '{' + hostCSS(body.slice(1, body.lastIndexOf('}')), tag) + '}'); continue; }
    if (sel.startsWith('@')) { out.push(r); continue; }
    out.push(sel.split(',').map(x => { x = x.trim(); return x === tag || x.startsWith(tag + ' ') || x.startsWith(tag + '.') || x.startsWith(tag + '[') || x.startsWith(tag + ':') || x.startsWith(tag + '>') ? x : tag + ' ' + x; }).join(',') + body);
  }
  return out.join('\n');
}
function hostCSS0(t, tag) { return String(t).replace(/:host\(([^()]*(?:\([^()]*\))?[^()]*)\)/g, tag + '$1').replace(/:host-context\([^)]*\)\s*/g, '').replace(/:host\b/g, tag).replace(/::slotted\(([^)]*)\)/g, '$1').replace(/::part\([^)]*\)/g, ''); }
function serIn(c, tag) {
  if (c.nodeType === 1 && c.localName === 'slot') {
    const host = slotHost[slotHost.length - 1], name = c.getAttribute('name') || '';
    const kids = host.childNodes.filter(k => k.nodeType === 1 ? (k.getAttribute('slot') || '') === name : (name === '' && (k.nodeType === 3)));
    if (kids.length) { slotHost.pop(); let o = ''; try { for (const k of kids) o += ser(k); } finally { slotHost.push(host); } return '<span style="display:contents" data-bega-slot="">' + o + '</span>'; }
    let o = ''; for (const k of c.childNodes) o += serIn(k, tag); return o;          // contenido por defecto del slot
  }
  if (c.nodeType === 1 && c.localName === 'style') return '<style>' + hostCSS(c.textContent, tag) + '</style>';
  if (c.nodeType === 1 && !c._shadow) return ser(c, k => serIn(k, tag));   // los <slot> anidados también se rellenan
  return ser(c);
}

// ---------------- CSSOM: hojas de estilo que el JS rellena con insertRule (styled-components, emotion, Lit) ----------------
function splitRules(t) {                     // texto CSS -> reglas de primer nivel
  const out = []; let d = 0, st = 0, q = 0;
  t = String(t || '').replace(/\/\*[\s\S]*?\*\//g, '');
  for (let i = 0; i < t.length; i++) { const c = t[i];
    if (q) { if (c === q && t[i - 1] !== '\\') q = 0; continue; }
    if (c === '"' || c === "'") q = c; else if (c === '{') d++; else if (c === '}') { d--; if (d === 0) { const r = t.slice(st, i + 1).trim(); if (r) out.push(r); st = i + 1; } }
    else if (c === ';' && d === 0) { const r = t.slice(st, i + 1).trim(); if (r.startsWith('@')) out.push(r); st = i + 1; } }
  return out;
}
class CSSRule_ { constructor(t, sh) { this.cssText = t; this.parentStyleSheet = sh; const b = t.indexOf('{'); this.selectorText = b > 0 ? t.slice(0, b).trim() : ''; this.type = t.startsWith('@media') ? 4 : t.startsWith('@') ? 0 : 1; this.cssRules = []; this.style = { cssText: b > 0 ? t.slice(b + 1, t.lastIndexOf('}')) : '' }; } }
class CSSStyleSheet_ {
  constructor(o) { this.ownerNode = null; this._r = []; this._mod = false; this.disabled = false; this.type = 'text/css'; this.href = null; this.media = { mediaText: '', length: 0 }; this.title = null; }
  get cssRules() { return this._r; } get rules() { return this._r; }
  insertRule(r, i) { i = i === undefined ? 0 : +i; if (i < 0 || i > this._r.length) throw new DOMException_('índice', 'IndexSizeError'); this._r.splice(i, 0, new CSSRule_(String(r), this)); this._mod = true; touch(); return i; }
  deleteRule(i) { this._r.splice(+i, 1); this._mod = true; touch(); }
  addRule(sel, st, i) { return this.insertRule(sel + '{' + st + '}', i === undefined ? this._r.length : i); }
  removeRule(i) { this.deleteRule(i || 0); }
  replaceSync(t) { this._r = splitRules(t).map(x => new CSSRule_(x, this)); this._mod = true; touch(); }
  replace(t) { this.replaceSync(t); return Promise.resolve(this); }
  _text() { return this._r.map(x => x.cssText).join('\n'); }
}
function sheetOf(el) {
  if (el._sheet) return el._sheet;
  const ln = el.localName;
  if (ln === 'style') { const sh = new CSSStyleSheet_(); sh.ownerNode = el; sh._r = splitRules(el.textContent).map(x => new CSSRule_(x, sh)); el._sheet = sh; return sh; }
  if (ln === 'link' && /stylesheet/i.test(el.getAttribute('rel') || '')) { const sh = new CSSStyleSheet_(); sh.ownerNode = el; sh.href = el.href; el._sheet = sh; return sh; }
  return null;
}
// ---------------- Path2D, WebSocket y Worker (de momento: lo justo para que las webs sigan) ----------------
class Path2D_ {
  constructor(p) { this._c = []; if (p instanceof Path2D_) this._c = p._c.slice(); else if (typeof p === 'string') svgPathTo(this, p); }
  _replay(ctx) { for (const [k, a] of this._c) ctx[k](...a); }
  addPath(p, m) { if (!(p instanceof Path2D_)) return; if (!m) { this._c.push(...p._c); return; } this._c.push(['save', []], ['transform', [m.a ?? 1, m.b ?? 0, m.c ?? 0, m.d ?? 1, m.e ?? 0, m.f ?? 0]], ...p._c, ['restoreTf', []]); }
  roundRect(x, y, w, h, r) { cvRoundRect(this, x, y, w, h, r); }
}
for (const k of ['closePath', 'moveTo', 'lineTo', 'bezierCurveTo', 'quadraticCurveTo', 'arc', 'arcTo', 'ellipse', 'rect']) Path2D_.prototype[k] = function (...a) { this._c.push([k, a]); };
CanvasRenderingContext2D_.prototype.restoreTf = function () { const o = this._st.pop(); if (o) { this._s._m = o._m; B.cv_restore(this._id); this._tf(); } };
// «M10 10 L20 20 …» de SVG → órdenes del lienzo
function svgPathTo(t, d) {
  const tk = String(d).match(/[a-zA-Z]|[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?/g) || [];
  let i = 0, cmd = '', x = 0, y = 0, sx = 0, sy = 0, cx = 0, cy = 0, qx = 0, qy = 0, prev = '';
  const n = () => +tk[i++], num = () => i < tk.length && !/[a-zA-Z]/.test(tk[i]);
  while (i < tk.length) {
    if (/[a-zA-Z]/.test(tk[i])) cmd = tk[i++]; else if (!cmd) { i++; continue; }
    const rel = cmd === cmd.toLowerCase(), C = cmd.toUpperCase(), ox = rel ? x : 0, oy = rel ? y : 0;
    if (C === 'Z') { t.closePath(); x = sx; y = sy; prev = 'Z'; continue; }
    if (!num()) { cmd = ''; continue; }
    if (C === 'M') { x = ox + n(); y = oy + n(); t.moveTo(x, y); sx = x; sy = y; cmd = rel ? 'l' : 'L'; }
    else if (C === 'L') { x = ox + n(); y = oy + n(); t.lineTo(x, y); }
    else if (C === 'H') { x = ox + n(); t.lineTo(x, y); }
    else if (C === 'V') { y = (rel ? y : 0) + n(); t.lineTo(x, y); }
    else if (C === 'C') { const a = ox + n(), b = oy + n(); cx = ox + n(); cy = oy + n(); x = ox + n(); y = oy + n(); t.bezierCurveTo(a, b, cx, cy, x, y); }
    else if (C === 'S') { const a = /[CS]/.test(prev) ? 2 * x - cx : x, b = /[CS]/.test(prev) ? 2 * y - cy : y; cx = ox + n(); cy = oy + n(); x = ox + n(); y = oy + n(); t.bezierCurveTo(a, b, cx, cy, x, y); }
    else if (C === 'Q') { qx = ox + n(); qy = oy + n(); x = ox + n(); y = oy + n(); t.quadraticCurveTo(qx, qy, x, y); }
    else if (C === 'T') { qx = /[QT]/.test(prev) ? 2 * x - qx : x; qy = /[QT]/.test(prev) ? 2 * y - qy : y; x = ox + n(); y = oy + n(); t.quadraticCurveTo(qx, qy, x, y); }
    else if (C === 'A') {
      let rx = Math.abs(n()), ry = Math.abs(n()); const ph = n() * Math.PI / 180, fa = n(), fs = n(), x2 = ox + n(), y2 = oy + n();
      if (!rx || !ry) { t.lineTo(x2, y2); }
      else {
        const cp = Math.cos(ph), sp = Math.sin(ph), dx = (x - x2) / 2, dy = (y - y2) / 2, x1p = cp * dx + sp * dy, y1p = -sp * dx + cp * dy;
        const lam = x1p * x1p / (rx * rx) + y1p * y1p / (ry * ry); if (lam > 1) { rx *= Math.sqrt(lam); ry *= Math.sqrt(lam); }
        let num_ = rx * rx * ry * ry - rx * rx * y1p * y1p - ry * ry * x1p * x1p; if (num_ < 0) num_ = 0;
        let k = Math.sqrt(num_ / (rx * rx * y1p * y1p + ry * ry * x1p * x1p)); if (fa === fs) k = -k;
        const cxp = k * rx * y1p / ry, cyp = -k * ry * x1p / rx, ccx = cp * cxp - sp * cyp + (x + x2) / 2, ccy = sp * cxp + cp * cyp + (y + y2) / 2;
        const ang = (ux, uy, vx, vy) => Math.atan2(ux * vy - uy * vx, ux * vx + uy * vy);
        const a0 = ang(1, 0, (x1p - cxp) / rx, (y1p - cyp) / ry); let da = ang((x1p - cxp) / rx, (y1p - cyp) / ry, (-x1p - cxp) / rx, (-y1p - cyp) / ry);
        if (!fs && da > 0) da -= 2 * Math.PI; else if (fs && da < 0) da += 2 * Math.PI;
        t.ellipse(ccx, ccy, rx, ry, ph, a0, a0 + da, !fs);
      }
      x = x2; y = y2;
    }
    else { i++; }
    prev = C;
  }
}
// WebSocket de verdad: la conexión la lleva el C (ws.c); aquí solo el objeto y sus eventos
const wsMap = new Map(); let wsNext = 1;
class CloseEvent_ extends Event_ { constructor(t, o) { super(t, o); o = o || {}; this.code = o.code || 0; this.reason = o.reason || ''; this.wasClean = !!o.wasClean; } }
class WebSocket_ extends EventTarget_ {
  constructor(url, protocols) {
    super(); let u = String(url);
    if (/^https?:/i.test(u)) u = u.replace(/^http/i, 'ws'); else if (!/^wss?:/i.test(u)) u = absURL(u).replace(/^http/i, 'ws');
    if (/#/.test(u)) throw new DOMException_("Failed to construct 'WebSocket': The URL contains a fragment identifier.", 'SyntaxError');
    this.url = u; this.readyState = 0; this.protocol = ''; this.extensions = ''; this.bufferedAmount = 0; this._bt = 'blob';
    const pr = protocols == null ? [] : Array.isArray(protocols) ? protocols.map(String) : [String(protocols)];
    this._id = wsNext++; wsMap.set(this._id, this);
    const org = (() => { try { return new URL_(B.url).origin; } catch (e) { return ''; } })();
    B.ws('o', this._id, u, pr.join(', ') + '\n' + org);     // 'o' url \n protocolos \n origen
  }
  get binaryType() { return this._bt; } set binaryType(v) { if (v === 'blob' || v === 'arraybuffer') this._bt = v; }
  send(d) {
    if (this.readyState === 0) throw new DOMException_("Failed to execute 'send' on 'WebSocket': Still in CONNECTING state.", 'InvalidStateError');
    if (this.readyState !== 1) return;
    if (typeof d === 'string') B.ws('t', this._id, d);
    else if (d instanceof ArrayBuffer) B.ws('b', this._id, d);
    else if (ArrayBuffer.isView(d)) B.ws('b', this._id, d.buffer.slice(d.byteOffset, d.byteOffset + d.byteLength));
    else if (d instanceof Blob_) B.ws('b', this._id, d._ab);
    else B.ws('t', this._id, String(d));
  }
  close(code, reason) {
    if (code !== undefined && code !== 1000 && (code < 3000 || code > 4999)) throw new DOMException_("Failed to execute 'close' on 'WebSocket': The close code must be either 1000, or between 3000 and 4999.", 'InvalidAccessError');
    if (this.readyState >= 2) return;
    this.readyState = 2; B.ws('c', this._id, code || 1000, String(reason || ''));
  }
}
for (const ev of ['open', 'message', 'close', 'error']) Object.defineProperty(WebSocket_.prototype, 'on' + ev, { get() { return this['_on' + ev] || null; }, set(f) { this['_on' + ev] = f; }, configurable: true });
G.__bega_ws = function (id, kind, data, code) {
  const ws = wsMap.get(id); if (!ws) return;
  if (kind === 1) { ws.readyState = 1; ws.protocol = data || ''; ws.dispatchEvent(new Event_('open')); }
  else if (kind === 2 || kind === 3) {
    if (ws.readyState !== 1) return;
    const d = kind === 2 ? data : ws._bt === 'arraybuffer' ? data : new Blob_([data]);
    ws.dispatchEvent(new MessageEvent_('message', { data: d, origin: ws.url.replace(/^(wss?:\/\/[^/]+).*$/, '$1') }));
  } else {
    wsMap.delete(id);
    const was = ws.readyState; ws.readyState = 3;
    if (kind === 5) ws.dispatchEvent(new Event_('error'));
    ws.dispatchEvent(new CloseEvent_('close', { code: kind === 5 ? 1006 : code || 1005, reason: kind === 4 ? data || '' : '', wasClean: kind === 4 && code !== 1006 && was !== 0 }));
  }
};
WebSocket_.CONNECTING = 0; WebSocket_.OPEN = 1; WebSocket_.CLOSING = 2; WebSocket_.CLOSED = 3;
class Worker_ extends EventTarget_ {
  constructor(url) { super(); this.url = String(url);
    addTimer(() => { const e = new Event_('error'); e.message = 'Bega: los Workers aún no están disponibles'; if (this.onerror) try { this.onerror(e); } catch (x) { report(x); } this.dispatchEvent(e); }, 1, [], false); }
  postMessage() {} terminate() {}
}
// ---------------- document ----------------
class Document_ extends Node_ {
  constructor() { super(9, '#document'); this.readyState = 'loading'; this.activeElement = null; this._cookie = ''; this.visibilityState = 'visible'; this.hidden = false; this.characterSet = 'UTF-8'; this.compatMode = 'CSS1Compat'; this.referrer = B.referrer || ''; this.fullscreenElement = null; this.webkitFullscreenElement = null; this.fullscreenEnabled = true; this.webkitFullscreenEnabled = true;
    this.fonts = Object.assign(new EventTarget_(), { status: 'loaded', ready: Promise.resolve(), _s: new Set(), check() { return true; }, load() { return Promise.resolve([]); }, add(f) { this._s.add(f); return this; }, delete(f) { return this._s.delete(f); }, has(f) { return this._s.has(f); }, clear() { this._s.clear(); }, forEach(fn) { this._s.forEach(x => fn(x, x, this)); }, get size() { return this._s.size; }, [Symbol.iterator]() { return this._s[Symbol.iterator](); }, onloading: null, onloadingdone: null }); this.fonts.ready = Promise.resolve(this.fonts); }
  get styleSheets() { const a = []; for (const n of walk(this)) if (n.nodeType === 1 && (n.localName === 'style' || n.localName === 'link')) { const sh = sheetOf(n); if (sh) a.push(sh); } a.item = i => a[i] || null; return a; }
  get adoptedStyleSheets() { return this._adopted || (this._adopted = []); } set adoptedStyleSheets(v) { this._adopted = Array.from(v || []); touch(); }
  exitFullscreen() { return exitFs(); } webkitExitFullscreen() { return exitFs(); } webkitCancelFullScreen() { return exitFs(); }
  elementFromPoint(x, y) { let best = null, ba = 1e18; for (const [id, b] of boxes) { if (x >= b[0] && x < b[0] + b[2] && y + boxScroll >= b[1] && y + boxScroll < b[1] + b[3]) { const a = b[2] * b[3]; if (a <= ba) { const el = nidMap.get(id); if (el) { best = el; ba = a; } } } } return best || this.body; }
  elementsFromPoint(x, y) { const e = this.elementFromPoint(x, y); const r = []; for (let n = e; n && n.nodeType === 1; n = n.parentNode) r.push(n); return r; }
  get documentElement() { return this.childNodes.find(c => c.nodeType === 1) || null; }
  get head() { return this._find('head'); } get body() { return this._fb || this._find('body'); }   // en un marco unido, el <body> del marco es su caja
  _find(t) { const h = this.documentElement; return h ? h.childNodes.find(c => c.localName === t) || null : null; }
  get title() { const t = this.querySelector('title'); return t ? t.textContent.trim() : ''; }
  set title(v) { let t = this.querySelector('title'); if (!t && this.head) { t = this.createElement('title'); this.head.appendChild(t); } if (t) t.textContent = v; }
  get cookie() { try { return B.cookies(); } catch (e) { return this._cookie; } } set cookie(v) { try { B.setcookie(String(v)); } catch (e) {} }
  get location() { return G.location; } set location(v) { G.location.href = v; }
  get defaultView() { return G; }
  get URL() { return B.url; } get documentURI() { return B.url; } get baseURI() { return B.url; } get domain() { return G.location.hostname; }
  get scrollingElement() { return this.documentElement; }
  get forms() { return this.querySelectorAll('form'); } get images() { return this.querySelectorAll('img'); } get links() { return this.querySelectorAll('a[href]'); } get scripts() { return this.querySelectorAll('script'); }
  get currentScript() { return curScript; }
  createElement(t, o) { t = String(t).toLowerCase(); const C = ceReg.get(t); if (C) { try { const e = new C(); if (e && e.nodeType === 1) return e; } catch (x) { report(x); } } const e = new Element_(t); if (o && o.is) e.setAttribute('is', o.is); return e; }
  createElementNS(ns, t) { const e = new Element_(t); if (ns === 'http://www.w3.org/2000/svg' && SVGP[String(t).toLowerCase()] !== undefined) Object.setPrototypeOf(e, SVGP[String(t).toLowerCase()] || SVGElement_.prototype); return e; }
  createTextNode(d) { return new Text_(String(d)); } createComment(d) { return new Comment_(String(d)); }
  createDocumentFragment() { return new Fragment_(); }
  createEvent() { return new Event_(''); }
  createRange() { return { selectNodeContents() {}, setStart() {}, setEnd() {}, collapse() {}, createContextualFragment: h => { const f = new Fragment_(); parseInto(f, h); return f; }, getBoundingClientRect: () => ({}) }; }
  createTreeWalker(root) { const l = walk(root); let k = -1; return { currentNode: root, nextNode() { k++; return this.currentNode = l[k] || null; } }; }
  importNode(n, d) { return n.cloneNode(d); } adoptNode(n) { return n; }
  getElementById(id) { return walk(this).find(e => e.getAttribute('id') === String(id)) || null; }
  getElementsByName(n) { return nodeList(walk(this).filter(e => e.getAttribute('name') === n)); }
  querySelector(s) { return qsa(this, s, true)[0] || null; } querySelectorAll(s) { return nodeList(qsa(this, s, false)); }
  getElementsByTagName(t) { return Element_.prototype.getElementsByTagName.call(this, t); }
  getElementsByClassName(c) { return Element_.prototype.getElementsByClassName.call(this, c); }
  write(...a) { const h = a.join(''); const f = new Fragment_(); parseInto(f, h); if (curScript && curScript.parentNode) curScript.parentNode.insertBefore(f, curScript.nextSibling ? curScript.nextSibling : null); else if (this.body) this.body.appendChild(f); }
  writeln(...a) { this.write(...a, '\n'); }
  open() {} close() {}
  hasFocus() { return true; } execCommand() { return false; }
  // document.implementation: documentos aparte (jQuery lo usa al arrancar y en $.parseHTML)
  get implementation() { return this._impl || (this._impl = DOMImpl); }
}
const DOMImpl = {
  createHTMLDocument(title) {
    const d = new Document_(), h = new Element_('html'), hd = new Element_('head'), b = new Element_('body');
    d.readyState = 'complete'; d.appendChild(h); h.appendChild(hd); h.appendChild(b);
    if (title !== undefined) { const t = new Element_('title'); t.textContent = String(title); hd.appendChild(t); }
    return d;
  },
  createDocument(ns, qname) { const d = new Document_(); d.readyState = 'complete'; if (qname) d.appendChild(d.createElementNS(ns, qname)); return d; },
  createDocumentType(name, publicId, systemId) { return new DocumentType_(name, publicId, systemId); },
  hasFeature() { return true; },
};
let document = new Document_(), curScript = null;

// ---------------- window ----------------
function absURL(u) {
  u = String(u); if (/^[a-z][a-z0-9+.-]*:/i.test(u)) return u;
  const base = B.url; const m = base.match(/^([a-z]+:)\/\/([^/?#]*)([^?#]*)/i); if (!m) return u;
  if (u.startsWith('//')) return m[1] + u;
  if (u.startsWith('/')) return m[1] + '//' + m[2] + u;
  if (u.startsWith('#')) return base.replace(/#.*$/, '') + u;
  if (u.startsWith('?')) return m[1] + '//' + m[2] + m[3] + u;
  const dir = m[3].replace(/[^/]*$/, '') || '/';
  let path = (dir + u).split('/'); const out = [];
  for (const p of path) { if (p === '..') out.pop(); else if (p !== '.') out.push(p); }
  return m[1] + '//' + m[2] + out.join('/');
}
class URL_ {
  constructor(u, base) {
    u = String(u); if (base !== undefined && !/^[a-z][a-z0-9+.-]*:/i.test(u)) { const save = B.url; B.url = String(base); u = absURL(u); B.url = save; }
    else if (!/^[a-z][a-z0-9+.-]*:/i.test(u)) throw new TypeError('URL no válida: ' + u);
    const m = u.match(/^([a-z][a-z0-9+.-]*:)(?:\/\/([^/?#]*))?([^?#]*)(\?[^#]*)?(#.*)?$/i);
    this.protocol = m[1].toLowerCase(); this.host = m[2] || ''; this.pathname = m[3] || '/'; this.search = m[4] && m[4] !== '?' ? m[4] : ''; this.hash = m[5] && m[5] !== '#' ? m[5] : '';
    this.hostname = this.host.replace(/:\d+$/, ''); this.port = (this.host.match(/:(\d+)$/) || [])[1] || ''; this.username = ''; this.password = '';
  }
  get origin() { return this.protocol + '//' + this.host; }
  get href() { return this.protocol + (this.host || this.protocol === 'http:' || this.protocol === 'https:' ? '//' + this.host : '') + this.pathname + this.search + this.hash; }
  set href(v) { Object.assign(this, new URL_(v)); }
  get searchParams() { const sp = new URLSearchParams_(this.search); sp._url = this; return sp; }
  toString() { return this.href; } toJSON() { return this.href; }
}
URL_.createObjectURL = o => { if (o && typeof o._attach === 'function') { const u = 'blob:bega-mse-' + (blobN++); blobs.set(u, o); return u; } return 'blob:bega'; };
URL_.revokeObjectURL = u => { blobs.delete(String(u)); };
URL_.canParse = (u, b) => { try { new URL_(u, b); return true; } catch (e) { return false; } };
class DOMStringMap_ {}
// structuredClone de verdad: Map, Set, Date, RegExp, ArrayBuffer, arrays tipados, ciclos...
function sclone(v, seen) {
  if (v === null || typeof v !== 'object') { if (typeof v === 'function' || typeof v === 'symbol') throw new DOMException_('No se puede clonar', 'DataCloneError'); return v; }
  if (seen.has(v)) return seen.get(v);
  let o;
  if (v instanceof Date) o = new Date(v.getTime());
  else if (v instanceof RegExp) o = new RegExp(v.source, v.flags);
  else if (v instanceof ArrayBuffer) o = v.slice(0);
  else if (ArrayBuffer.isView(v)) o = new v.constructor(v.buffer.slice(v.byteOffset, v.byteOffset + v.byteLength));
  else if (v instanceof Map) { o = new Map(); seen.set(v, o); for (const [k, x] of v) o.set(sclone(k, seen), sclone(x, seen)); return o; }
  else if (v instanceof Set) { o = new Set(); seen.set(v, o); for (const x of v) o.add(sclone(x, seen)); return o; }
  else if (Array.isArray(v)) { o = []; seen.set(v, o); for (let i = 0; i < v.length; i++) o[i] = sclone(v[i], seen); return o; }
  else if (v instanceof Error) { o = new Error(v.message); o.name = v.name; }
  else { o = {}; seen.set(v, o); for (const k of Object.keys(v)) o[k] = sclone(v[k], seen); return o; }
  seen.set(v, o); return o;
}
class URLSearchParams_ {
  [Symbol.iterator]() { return this._l.map(x => [x[0], x[1]])[Symbol.iterator](); } entries() { return this[Symbol.iterator](); } keys() { return this._l.map(x => x[0])[Symbol.iterator](); } values() { return this._l.map(x => x[1])[Symbol.iterator](); } forEach(f) { this._l.forEach(x => f(x[1], x[0], this)); } get size() { return this._l.length; } sort() { this._l.sort((a, b) => a[0] < b[0] ? -1 : a[0] > b[0] ? 1 : 0); }
  constructor(s) { this._l = []; if (s && typeof s === 'object') { for (const k of Object.keys(s)) this._l.push([k, String(s[k])]); return; }
    s = String(s || '').replace(/^\?/, ''); if (s) for (const p of s.split('&')) { const i = p.indexOf('='); const d = x => { try { return decodeURIComponent(x.replace(/\+/g, ' ')); } catch (e) { return x; } }; this._l.push(i < 0 ? [d(p), ''] : [d(p.slice(0, i)), d(p.slice(i + 1))]); } }
  get(k) { const e = this._l.find(x => x[0] === k); return e ? e[1] : null; } getAll(k) { return this._l.filter(x => x[0] === k).map(x => x[1]); }
  has(k) { return this._l.some(x => x[0] === k); } set(k, v) { this.delete(k); this._l.push([k, String(v)]); this._sync(); } append(k, v) { this._l.push([k, String(v)]); this._sync(); }
  delete(k) { this._l = this._l.filter(x => x[0] !== k); this._sync(); }
  _sync() { if (this._url) this._url.search = this._l.length ? '?' + this.toString() : ''; }
  forEach(f) { this._l.forEach(x => f(x[1], x[0], this)); } entries() { return this._l[Symbol.iterator](); } keys() { return this._l.map(x => x[0])[Symbol.iterator](); } values() { return this._l.map(x => x[1])[Symbol.iterator](); }
  [Symbol.iterator]() { return this._l[Symbol.iterator](); }
  toString() { return this._l.map(x => encodeURIComponent(x[0]) + '=' + encodeURIComponent(x[1])).join('&'); }
}
const loc = {};
['href', 'protocol', 'host', 'hostname', 'port', 'pathname', 'search', 'hash', 'origin'].forEach(k => Object.defineProperty(loc, k, {
  get() { return new URL_(B.url)[k]; },
  set(v) { if (k === 'hash') { B.url = B.url.replace(/#.*$/, '') + (String(v).startsWith('#') ? v : '#' + v); return; } if (k === 'href') { B.nav(absURL(v)); return; } const u = new URL_(B.url); u[k] = v; B.nav(u.href); }, enumerable: true }));
loc.assign = u => B.nav(absURL(u)); loc.replace = u => B.nav(absURL(u)); loc.reload = () => B.nav(B.url); loc.toString = () => B.url;
const origin_ = () => { const m = /^[a-z]+:\/\/[^\/?#]+/i.exec(B.url || ''); return m ? m[0] : 'local'; };
const pstore = () => { const org = origin_(); let m; try { m = new Map(Object.entries(JSON.parse(B.lsload(org) || '{}'))); } catch (e) { m = new Map(); }
  const save = () => { try { B.lssave(org, JSON.stringify(Object.fromEntries(m))); } catch (e) {} };
  return { getItem: k => m.has(String(k)) ? m.get(String(k)) : null, setItem: (k, v) => { m.set(String(k), String(v)); save(); }, removeItem: k => { m.delete(String(k)); save(); }, clear: () => { m.clear(); save(); }, key: i => [...m.keys()][i] ?? null, get length() { return m.size; } }; };
const store = () => { const m = new Map(); return { getItem: k => m.has(String(k)) ? m.get(String(k)) : null, setItem: (k, v) => m.set(String(k), String(v)), removeItem: k => m.delete(String(k)), clear: () => m.clear(), key: i => [...m.keys()][i] ?? null, get length() { return m.size; } }; };

// temporizadores: el C llama a __bega_tick(ahora) en cada fotograma
let timers = [], timerId = 1;
function addTimer(f, ms, args, rep) { if (typeof f !== 'function') { const code = String(f); f = () => (0, eval)(code); } const id = timerId++; timers.push({ id, f, args, at: B.now() + Math.max(0, +ms || 0), rep: rep ? Math.max(4, +ms || 0) : 0 }); return id; }
function clearTimer(id) { timers = timers.filter(t => t.id !== id); }

// peticiones de red (fetch y XMLHttpRequest): el C las hace en segundo plano y avisa
const pending = new Map(); let reqId = 1;
function netRequest(url, method, body, headers) {
  if (/^data:/i.test(String(url))) {                         // data:... sin red
    try { url = String(url); const c = url.indexOf(','), meta = url.slice(5, c), raw = url.slice(c + 1); let bytes;
      if (/;base64/i.test(meta)) { const bs = G.atob(raw.replace(/\s/g, '')); bytes = new Uint8Array(bs.length); for (let i = 0; i < bs.length; i++) bytes[i] = bs.charCodeAt(i); }
      else bytes = new TextEncoder_().encode(decodeURIComponent(raw));
      return Promise.resolve({ status: 200, body: new TextDecoder_().decode(bytes), headers: { 'content-type': meta.split(';')[0] || 'text/plain' }, url, bytes: bytes.buffer });
    } catch (e) { return Promise.reject(new TypeError('Failed to fetch')); }
  }
  let hs = ''; if (headers) for (const k of Object.keys(headers)) { const kl = k.toLowerCase(); if (kl === 'host' || kl === 'content-length' || kl === 'cookie' || kl === 'connection') continue; hs += k + ': ' + String(headers[k]).replace(/[\r\n]/g, ' ') + '\r\n'; }
  if (body != null && typeof body === 'object' && !(headers && Object.keys(headers).some(k => k.toLowerCase() === 'content-type'))) { if (body instanceof URLSearchParams_) { hs += 'Content-Type: application/x-www-form-urlencoded\r\n'; } }
  if (body != null && typeof body === 'string' && method && method !== 'GET' && !/content-type:/i.test(hs)) hs += 'Content-Type: text/plain;charset=UTF-8\r\n';
  let bin = null;                                                       // cuerpos binarios (gzip, protobuf...) tal cual
  if (body != null && typeof body === 'object') { if (body instanceof ArrayBuffer) bin = body; else if (body.buffer instanceof ArrayBuffer) bin = body.buffer.slice(body.byteOffset, body.byteOffset + body.byteLength); else if (body instanceof Blob_) bin = body._ab; }
  return new Promise((res, rej) => { const id = reqId++; pending.set(id, { res, rej }); B.fetch(id, absURL(url), method || 'GET', bin ? '' : body == null ? '' : String(body), hs, bin); });
}
class Headers_ { constructor(h) { this._m = new Map(); if (h) { if (h instanceof Headers_) h.forEach((v, k) => this.set(k, v)); else if (Array.isArray(h)) h.forEach(([k, v]) => this.set(k, v)); else for (const k of Object.keys(h)) this.set(k, h[k]); } }
  get(k) { return this._m.get(String(k).toLowerCase()) ?? null; } set(k, v) { this._m.set(String(k).toLowerCase(), String(v)); } append(k, v) { k = String(k).toLowerCase(); const o = this._m.get(k); this._m.set(k, o != null ? o + ', ' + v : String(v)); } has(k) { return this._m.has(String(k).toLowerCase()); } delete(k) { this._m.delete(String(k).toLowerCase()); }
  forEach(f, t) { this._m.forEach((v, k) => f.call(t, v, k, this)); } entries() { return this._m.entries(); } keys() { return this._m.keys(); } values() { return this._m.values(); } getSetCookie() { const v = this._m.get('set-cookie'); return v ? [v] : []; } [Symbol.iterator]() { return this._m.entries(); } }
class ReadableStream_ { constructor(chunks) { this._c = chunks || []; this.locked = false; }
  getReader() { this.locked = true; const c = this._c; return { read: () => Promise.resolve(c.length ? { done: false, value: c.shift() } : { done: true, value: undefined }), releaseLock: () => { this.locked = false; }, cancel: () => Promise.resolve(), closed: Promise.resolve() }; }
  cancel() { return Promise.resolve(); } [Symbol.asyncIterator]() { const r = this.getReader(); return { next: () => r.read() }; } }
class Blob_ { constructor(parts, o) { const bs = []; for (const p of parts || []) { if (p instanceof Blob_) bs.push(new Uint8Array(p._ab)); else if (p instanceof ArrayBuffer) bs.push(new Uint8Array(p)); else if (p && p.buffer instanceof ArrayBuffer) bs.push(new Uint8Array(p.buffer, p.byteOffset, p.byteLength)); else bs.push(new TextEncoder_().encode(String(p))); }
    let n = 0; for (const b of bs) n += b.length; const u = new Uint8Array(n); let k = 0; for (const b of bs) { u.set(b, k); k += b.length; } this._ab = u.buffer; this.size = n; this.type = (o && o.type) || ''; }
  arrayBuffer() { return Promise.resolve(this._ab.slice(0)); } text() { return Promise.resolve(new TextDecoder_().decode(this._ab)); }
  slice(a, b, t) { const x = new Blob_([], { type: t }); x._ab = this._ab.slice(a, b); x.size = x._ab.byteLength; return x; }
  stream() { return new ReadableStream_([new Uint8Array(this._ab)]); } }
class TextEncoder_ {
  get encoding() { return 'utf-8'; }
  encode(s) { s = String(s ?? ''); const out = new Uint8Array(s.length * 3); const r = this._enc(s, out); return out.slice(0, r.written); }
  encodeInto(s, dst) { return this._enc(String(s), dst); }
  _enc(s, d) { let w = 0, i = 0; const n = d.length;
    for (; i < s.length; i++) { let c = s.charCodeAt(i);
      if (c >= 0xD800 && c < 0xDC00 && i + 1 < s.length) { const c2 = s.charCodeAt(i + 1); if (c2 >= 0xDC00 && c2 < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (c2 - 0xDC00); } else c = 0xFFFD; } else if (c >= 0xD800 && c < 0xE000) c = 0xFFFD;
      const k = c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4; if (w + k > n) break;
      if (k === 1) d[w++] = c; else if (k === 2) { d[w++] = 0xC0 | c >> 6; d[w++] = 0x80 | c & 63; } else if (k === 3) { d[w++] = 0xE0 | c >> 12; d[w++] = 0x80 | c >> 6 & 63; d[w++] = 0x80 | c & 63; } else { d[w++] = 0xF0 | c >> 18; d[w++] = 0x80 | c >> 12 & 63; d[w++] = 0x80 | c >> 6 & 63; d[w++] = 0x80 | c & 63; i++; } }
    return { read: i, written: w }; }
}
class TextDecoder_ {
  constructor(l, o) { this.encoding = String(l || 'utf-8').toLowerCase().replace(/^utf8$/, 'utf-8'); this.fatal = !!(o && o.fatal); this.ignoreBOM = !!(o && o.ignoreBOM); }
  decode(a) { if (!a) return ''; const u = a instanceof ArrayBuffer ? new Uint8Array(a) : new Uint8Array(a.buffer, a.byteOffset || 0, a.byteLength);
    if (this.encoding !== 'utf-8') { let s = ''; for (let i = 0; i < u.length; i += 8192) s += String.fromCharCode.apply(null, u.subarray(i, i + 8192)); return s; }
    const parts = []; let cs = []; let i = (!this.ignoreBOM && u[0] === 0xEF && u[1] === 0xBB && u[2] === 0xBF) ? 3 : 0;
    const bad = () => { if (this.fatal) throw new TypeError("Failed to execute 'decode' on 'TextDecoder': The encoded data was not valid for encoding utf-8"); cs.push(0xFFFD); };
    for (; i < u.length;) { const b = u[i];
      if (b < 0x80) { cs.push(b); i++; }
      else if (b >= 0xC2 && b < 0xE0 && i + 1 < u.length && (u[i + 1] & 0xC0) === 0x80) { cs.push((b & 31) << 6 | u[i + 1] & 63); i += 2; }
      else if (b >= 0xE0 && b < 0xF0 && i + 2 < u.length && (u[i + 1] & 0xC0) === 0x80 && (u[i + 2] & 0xC0) === 0x80) { const c = (b & 15) << 12 | (u[i + 1] & 63) << 6 | u[i + 2] & 63; if (c < 0x800 || (c >= 0xD800 && c < 0xE000)) bad(); else cs.push(c); i += 3; }
      else if (b >= 0xF0 && b < 0xF5 && i + 3 < u.length && (u[i + 1] & 0xC0) === 0x80 && (u[i + 2] & 0xC0) === 0x80 && (u[i + 3] & 0xC0) === 0x80) { const c = (b & 7) << 18 | (u[i + 1] & 63) << 12 | (u[i + 2] & 63) << 6 | u[i + 3] & 63; if (c < 0x10000 || c > 0x10FFFF) bad(); else { const v = c - 0x10000; cs.push(0xD800 + (v >> 10), 0xDC00 + (v & 1023)); } i += 4; }
      else { bad(); i++; }
      if (cs.length > 8000) { parts.push(String.fromCharCode.apply(null, cs)); cs = []; } }
    parts.push(String.fromCharCode.apply(null, cs)); return parts.join(''); }
}
class Response_ {
  constructor(body, o) { o = o || {}; this._ab = o.bytes || (body instanceof ArrayBuffer ? body : null); this._b = body == null ? '' : typeof body === 'string' ? body : body instanceof ArrayBuffer ? null : String(body); this.status = o.status ?? 200; this.statusText = o.statusText || ''; this.ok = this.status >= 200 && this.status < 300; this.headers = new Headers_(o.headers); this.url = o.url || ''; this.redirected = false; this.type = 'basic'; this.bodyUsed = false; }
  _text() { if (this._b == null) this._b = new TextDecoder_().decode(this._ab); return this._b; }
  _bytes() { if (!this._ab) this._ab = new TextEncoder_().encode(this._b).buffer; return this._ab; }
  text() { this.bodyUsed = true; return Promise.resolve(this._text()); }
  json() { this.bodyUsed = true; return new Promise((r, j) => { try { r(JSON.parse(this._text())); } catch (e) { j(e); } }); }
  arrayBuffer() { this.bodyUsed = true; return Promise.resolve(this._bytes().slice(0)); }
  bytes() { return this.arrayBuffer().then(b => new Uint8Array(b)); }
  blob() { this.bodyUsed = true; const b = new Blob_([this._bytes()], { type: this.headers.get('content-type') || '' }); return Promise.resolve(b); }
  get body() { if (this._body === undefined) this._body = new ReadableStream_([new Uint8Array(this._bytes())]); return this._body; }
  clone() { return new Response_(this._b, Object.assign({}, this, { bytes: this._ab, headers: Object.fromEntries(this.headers._m) })); }
}
class Request_ { constructor(u, o) { o = o || {}; const r = u instanceof Request_ ? u : null; this.url = r ? r.url : absURL(String(u)); this.method = String(o.method || (r && r.method) || 'GET').toUpperCase(); this.headers = new Headers_(o.headers || (r && r.headers)); this.body = o.body !== undefined ? o.body : r ? r.body : null; this.signal = o.signal || (r && r.signal) || new AbortSignal_(); this.credentials = o.credentials || 'same-origin'; this.mode = o.mode || 'cors'; this.cache = o.cache || 'default'; this.redirect = 'follow'; this.referrer = ''; this.keepalive = !!o.keepalive; }
  clone() { return new Request_(this); } text() { return Promise.resolve(this.body == null ? '' : String(this.body)); } json() { return this.text().then(JSON.parse); } arrayBuffer() { return Promise.resolve(new TextEncoder_().encode(this.body == null ? '' : String(this.body)).buffer); } }
function fetch_(input, init) {
  const q = new Request_(input, init);
  const sig = q.signal; if (sig && sig.aborted) return Promise.reject(sig.reason);
  return new Promise((res, rej) => {
    if (sig) sig.addEventListener('abort', () => rej(sig.reason));
    netRequest(q.url, q.method, q.body, Object.fromEntries(q.headers._m)).then(r => res(new Response_(r.body, { status: r.status, headers: r.headers, url: r.url, bytes: r.bytes })), rej);
  });
}
class XHR_ extends EventTarget_ {
  constructor() { super(); this.readyState = 0; this.status = 0; this.responseText = ''; this.response = ''; this.responseType = ''; this._h = {}; this.timeout = 0; this.withCredentials = false; this.upload = new EventTarget_(); }
  open(m, u) { this._m = m; this._u = u; this.readyState = 1; }
  setRequestHeader(k, v) { this._h[k] = v; }
  getResponseHeader(k) { return this._rh ? this._rh[String(k).toLowerCase()] ?? null : null; }
  getAllResponseHeaders() { return this._rh ? Object.keys(this._rh).map(k => k + ': ' + this._rh[k]).join('\r\n') : ''; }
  abort() { this._ab = true; }
  send(body) {
    netRequest(this._u, (this._m || 'GET').toUpperCase(), body, this._h).then(r => {
      if (this._ab) return; this.status = r.status; this.responseText = r.body; this._rh = r.headers || {};
      const rt = this.responseType;
      this.response = rt === 'json' ? (() => { try { return JSON.parse(r.body); } catch (e) { return null; } })() : rt === 'arraybuffer' ? (r.bytes || new ArrayBuffer(0)) : rt === 'blob' ? new Blob_([r.bytes || '']) : r.body;
      if (rt === 'arraybuffer' || rt === 'blob') this.responseText = '';
      this.readyState = 4; const ev = new Event_('readystatechange'); this._fire(ev);
      if (typeof this.onreadystatechange === 'function') this.onreadystatechange(ev);
      this._fire(new Event_('load')); this._fire(new Event_('loadend'));
    }, e => { if (this._ab) return; this.readyState = 4; this.status = 0; this._fire(new Event_('error')); this._fire(new Event_('loadend')); });
  }
}
XHR_.DONE = 4; XHR_.OPENED = 1; XHR_.UNSENT = 0;
class MouseEvent_ extends Event_ { constructor(t, o) { super(t, o); o = o || {}; this.button = 0; this.clientX = o.clientX || 0; this.clientY = o.clientY || 0; this.pageX = 0; this.pageY = 0; this.shiftKey = false; this.ctrlKey = false; this.altKey = false; this.metaKey = false; } }
class CustomEvent_ extends Event_ { constructor(t, o) { super(t, o); this.detail = o && o.detail; } }
class KeyboardEvent_ extends Event_ { constructor(t, o) { super(t, o); o = o || {}; this.key = o.key || ''; this.code = o.code || ''; this.keyCode = o.keyCode || 0; } }
class ResizeObserver_ {
  constructor(cb) { this._cb = cb; this._els = new Map(); }
  observe(el) { if (this._els.has(el)) return; this._els.set(el, null); addTimer(() => this._check(), 0, [], false); if (!this._t) this._t = addTimer(() => this._check(), 1000, [], true); }
  _check() {
    const ents = [];
    for (const [el, last] of this._els) { const [w, h] = el._box ? el._box() : [0, 0]; if (last && last[0] === w && last[1] === h) continue; this._els.set(el, [w, h]);
      const r = { x: 0, y: 0, top: 0, left: 0, width: w, height: h, right: w, bottom: h }; const sz = [{ inlineSize: w, blockSize: h }];
      ents.push({ target: el, contentRect: r, borderBoxSize: sz, contentBoxSize: sz, devicePixelContentBoxSize: sz }); }
    if (ents.length) try { this._cb(ents, this); } catch (e) { report(e); }
  }
  unobserve(el) { this._els.delete(el); } disconnect() { this._els.clear(); if (this._t) { clearTimer(this._t); this._t = 0; } }
}
// Intl mínimo (QuickJS de Bega va sin Intl): números, fechas, plurales y comparación de texto
const Intl_ = (() => {
  const loc = l => (Array.isArray(l) ? l[0] : l) || 'es-ES';
  const group = (s, sep) => s.replace(/\B(?=(\d{3})+(?!\d))/g, sep);
  class NumberFormat { constructor(l, o) { this._l = loc(l); this._o = o || {}; }
    resolvedOptions() { return Object.assign({ locale: this._l, numberingSystem: 'latn', style: 'decimal' }, this._o); }
    format(n) { n = Number(n); const o = this._o; if (!isFinite(n)) return String(n);
      let mx = o.maximumFractionDigits ?? (o.style === 'percent' ? 0 : 3), mn = o.minimumFractionDigits ?? 0; if (mn > mx) mx = mn;
      if (o.style === 'percent') n *= 100;
      let suf = '';
      if (o.notation === 'compact') { const u = [[1e9, ' mil M'], [1e6, ' M'], [1e3, ' mil']]; for (const [v, t] of u) if (Math.abs(n) >= v) { n /= v; suf = t; mx = Math.abs(n) < 10 ? 1 : 0; break; } }
      let s = Math.abs(n).toFixed(mx); if (mx > mn) s = s.replace(new RegExp('0{1,' + (mx - mn) + '}$'), '').replace(/\.$/, '');
      const es = /^(es|de|it|pt|fr|ca|nl)/.test(this._l), dec = es ? ',' : '.', sep = es ? '.' : ',';
      let [i, f] = s.split('.'); if (o.useGrouping !== false && !(es && i.length <= 4)) i = group(i, sep);
      if (o.minimumIntegerDigits) i = i.padStart(o.minimumIntegerDigits, '0');
      let r = (n < 0 ? '-' : '') + i + (f ? dec + f : '') + suf;
      if (o.style === 'percent') r += es ? ' %' : '%'; if (o.style === 'currency') r = es ? r + ' ' + (o.currency === 'EUR' ? '€' : o.currency) : (o.currency === 'USD' ? '$' : o.currency + ' ') + r;
      if (o.style === 'unit' && o.unit) r += ' ' + o.unit;
      return r; }
    formatToParts(n) { return [{ type: 'integer', value: this.format(n) }]; } }
  const MES = ['ene', 'feb', 'mar', 'abr', 'may', 'jun', 'jul', 'ago', 'sept', 'oct', 'nov', 'dic'];
  class DateTimeFormat { constructor(l, o) { this._l = loc(l); this._o = o || {}; }
    resolvedOptions() { return Object.assign({ locale: this._l, calendar: 'gregory', numberingSystem: 'latn', timeZone: 'Europe/Madrid' }, this._o); }
    format(d) { d = d == null ? new Date() : new Date(d); const o = this._o, p = x => String(x).padStart(2, '0'); const out = [];
      const anyDate = o.year || o.month || o.day || o.dateStyle, anyTime = o.hour || o.minute || o.timeStyle;
      if (anyDate || !anyTime) { if (o.month === 'long' || o.month === 'short' || o.dateStyle === 'medium' || o.dateStyle === 'long') out.push((o.day !== undefined || o.dateStyle ? d.getDate() + ' ' : '') + MES[d.getMonth()] + (o.year || o.dateStyle ? ' ' + d.getFullYear() : '')); else out.push([o.day || !anyDate ? d.getDate() : null, o.month || !anyDate ? d.getMonth() + 1 : null, o.year || !anyDate ? d.getFullYear() : null].filter(x => x != null).join('/')); }
      if (anyTime) out.push(p(d.getHours()) + ':' + p(d.getMinutes()) + (o.second ? ':' + p(d.getSeconds()) : ''));
      return out.join(', '); }
    formatToParts(d) { return [{ type: 'literal', value: this.format(d) }]; } formatRange(a, b) { return this.format(a) + ' – ' + this.format(b); } }
  class PluralRules { constructor(l, o) { this._l = loc(l); this._o = o || {}; } select(n) { if (this._o.type === 'ordinal') return 'other'; return Math.abs(n) === 1 ? 'one' : 'other'; } resolvedOptions() { return { locale: this._l, pluralCategories: ['one', 'other'] }; } }
  class RelativeTimeFormat { constructor(l, o) { this._l = loc(l); } format(v, u) { u = String(u).replace(/s$/, ''); const n = Math.abs(v); const es = { second: 'segundo', minute: 'minuto', hour: 'hora', day: 'día', week: 'semana', month: 'mes', year: 'año' }[u] || u; const pl = n === 1 ? es : es === 'mes' ? 'meses' : es + 's'; return v < 0 ? 'hace ' + n + ' ' + pl : 'dentro de ' + n + ' ' + pl; } formatToParts(v, u) { return [{ type: 'literal', value: this.format(v, u) }]; } }
  class Collator { constructor(l, o) { this._o = o || {}; } compare(a, b) { a = String(a); b = String(b); if (this._o.sensitivity === 'base' || this._o.sensitivity === 'accent') { a = a.toLowerCase(); b = b.toLowerCase(); } return a < b ? -1 : a > b ? 1 : 0; } resolvedOptions() { return { locale: 'es-ES' }; } }
  class ListFormat { constructor(l, o) { this._o = o || {}; } format(a) { a = [...a]; return a.length < 2 ? a.join('') : a.slice(0, -1).join(', ') + (this._o.type === 'disjunction' ? ' o ' : ' y ') + a[a.length - 1]; } }
  class Locale { constructor(t) { this.baseName = String(t); const [lang, region] = this.baseName.split(/[-_]/); this.language = lang; this.region = region; } toString() { return this.baseName; } maximize() { return this; } minimize() { return this; } }
  class Segmenter { constructor(l, o) { this._g = (o && o.granularity) || 'grapheme'; } segment(s) { s = String(s); const parts = this._g === 'word' ? s.split(/(\s+)/).filter(Boolean) : [...s]; let i = 0; const segs = parts.map(x => { const r = { segment: x, index: i, input: s, isWordLike: /\w/.test(x) }; i += x.length; return r; }); return Object.assign(segs, { containing: k => segs.find(x => k >= x.index && k < x.index + x.segment.length) }); } }
  class DisplayNames { constructor(l, o) {} of(c) { return c; } }
  const sup = () => ['es-ES'];
  for (const C of [NumberFormat, DateTimeFormat, PluralRules, RelativeTimeFormat, Collator, ListFormat, Segmenter, DisplayNames]) C.supportedLocalesOf = sup;
  const fn = C => new Proxy(C, { apply: (t, th, a) => new t(...a) });   // como en Chrome: Intl.DateTimeFormat() sin «new» también vale (NumberFormat, DateTimeFormat, Collator)
  return { NumberFormat: fn(NumberFormat), DateTimeFormat: fn(DateTimeFormat), PluralRules, RelativeTimeFormat, Collator: fn(Collator), ListFormat, Locale, Segmenter, DisplayNames, getCanonicalLocales: l => [].concat(l || []), supportedValuesOf: () => [] };
})();
if (typeof Intl === 'undefined') { G.Intl = Intl_; if (!Number.prototype._blf) { Number.prototype.toLocaleString = function (l, o) { return new Intl_.NumberFormat(l, o).format(this); }; Number.prototype._blf = 1; } }
// IndexedDB en memoria (dura lo que dura la página): suficiente para las webs que guardan ajustes o cachés
const IDB = (() => {
  const dbs = new Map();                                    // nombre -> { version, stores: Map(nombre -> store) }
  const later = f => addTimer(f, 0, [], false);
  const cmp = (a, b) => { const t = x => x instanceof Date ? 2 : typeof x === 'number' ? 1 : typeof x === 'string' ? 3 : Array.isArray(x) ? 5 : 4;
    if (t(a) !== t(b)) return t(a) - t(b);
    if (Array.isArray(a)) { for (let i = 0; i < Math.min(a.length, b.length); i++) { const c = cmp(a[i], b[i]); if (c) return c; } return a.length - b.length; }
    const x = a instanceof Date ? +a : a, y = b instanceof Date ? +b : b; return x < y ? -1 : x > y ? 1 : 0; };
  class KeyRange { constructor(l, u, lo, uo) { this.lower = l; this.upper = u; this.lowerOpen = !!lo; this.upperOpen = !!uo; }
    includes(k) { if (this.lower !== undefined) { const c = cmp(k, this.lower); if (c < 0 || (c === 0 && this.lowerOpen)) return false; } if (this.upper !== undefined) { const c = cmp(k, this.upper); if (c > 0 || (c === 0 && this.upperOpen)) return false; } return true; }
    static only(k) { return new KeyRange(k, k); } static lowerBound(k, o) { return new KeyRange(k, undefined, o); } static upperBound(k, o) { return new KeyRange(undefined, k, false, o); } static bound(l, u, lo, uo) { return new KeyRange(l, u, lo, uo); } }
  const inRange = (q, k) => q === undefined || q === null ? true : q instanceof KeyRange ? q.includes(k) : cmp(q, k) === 0;
  const path = (v, p) => Array.isArray(p) ? p.map(x => path(v, x)) : String(p).split('.').reduce((o, k) => o == null ? undefined : o[k], v);
  class Req extends EventTarget_ { constructor(src, tx) { super(); this.source = src; this.transaction = tx; this.readyState = 'pending'; this.result = undefined; this.error = null; }
    _ok(r) { this.readyState = 'done'; this.result = r; this.dispatchEvent(new Event_('success')); }
    _fail(name) { this.readyState = 'done'; this.error = new DOMException_(name, name); this.dispatchEvent(new Event_('error', { cancelable: true })); } }
  class Cursor { constructor(req, list, i, store, keysOnly) { this._req = req; this._l = list; this._i = i; this._s = store; this.direction = 'next'; this.source = store; this._ko = keysOnly; this._set(); }
    _set() { const e = this._l[this._i]; this.key = e ? e[0] : undefined; this.primaryKey = e ? e[2] : undefined; if (!this._ko) this.value = e ? e[1] : undefined; }
    continue() { this._i++; this._set(); const r = this._req; later(() => r._ok(this._i < this._l.length ? this : null)); }
    advance(n) { this._i += n - 1; this.continue(); }
    update(v) { const r = new Req(this, null); this._s._data.set(JSON.stringify(this.primaryKey), [this.primaryKey, v]); later(() => r._ok(this.primaryKey)); return r; }
    delete() { const r = new Req(this, null); this._s._data.delete(JSON.stringify(this.primaryKey)); later(() => r._ok(undefined)); return r; } }
  function cursorReq(src, tx, entries, q, dir, keysOnly) {
    let l = entries.filter(e => inRange(q, e[0])).sort((a, b) => cmp(a[0], b[0]) || cmp(a[2], b[2])); if (dir && dir.startsWith('prev')) l.reverse();
    const r = new Req(src, tx); later(() => r._ok(l.length ? new Cursor(r, l, 0, src._store || src, keysOnly) : null)); return r; }
  class Index { constructor(store, name, kp, o) { this._store = store; this.name = name; this.keyPath = kp; this.unique = !!(o && o.unique); this.multiEntry = !!(o && o.multiEntry); this.objectStore = store; }
    _entries() { const out = []; for (const [pk, v] of this._store._data.values()) { const k = path(v, this.keyPath); if (k === undefined) continue; if (this.multiEntry && Array.isArray(k)) for (const x of k) out.push([x, v, pk]); else out.push([k, v, pk]); } return out; }
    get(q) { const r = new Req(this, this._store.transaction); const e = this._entries().filter(x => inRange(q, x[0])).sort((a, b) => cmp(a[0], b[0]))[0]; later(() => r._ok(e ? e[1] : undefined)); return r; }
    getKey(q) { const r = new Req(this, null); const e = this._entries().filter(x => inRange(q, x[0])).sort((a, b) => cmp(a[0], b[0]))[0]; later(() => r._ok(e ? e[2] : undefined)); return r; }
    getAll(q, n) { const r = new Req(this, null); const l = this._entries().filter(x => inRange(q, x[0])).sort((a, b) => cmp(a[0], b[0])).slice(0, n || Infinity).map(x => x[1]); later(() => r._ok(l)); return r; }
    getAllKeys(q, n) { const r = new Req(this, null); const l = this._entries().filter(x => inRange(q, x[0])).sort((a, b) => cmp(a[0], b[0])).slice(0, n || Infinity).map(x => x[2]); later(() => r._ok(l)); return r; }
    count(q) { const r = new Req(this, null); const n = this._entries().filter(x => inRange(q, x[0])).length; later(() => r._ok(n)); return r; }
    openCursor(q, d) { return cursorReq(this, null, this._entries(), q, d, false); } openKeyCursor(q, d) { return cursorReq(this, null, this._entries(), q, d, true); } }
  class Store { constructor(def, tx) { this._def = def; this._data = def.data; this.name = def.name; this.keyPath = def.keyPath; this.autoIncrement = def.autoIncrement; this.transaction = tx; }
    get indexNames() { return Object.assign([...this._def.indexes.keys()], { contains: n => this._def.indexes.has(n) }); }
    _key(v, k) { if (this.keyPath != null) { k = path(v, this.keyPath); if (k === undefined && this.autoIncrement) { k = ++this._def.seq; if (typeof this.keyPath === 'string') v[this.keyPath] = k; } } else if (k === undefined && this.autoIncrement) k = ++this._def.seq; else if (typeof k === 'number' && k > this._def.seq) this._def.seq = Math.floor(k); return k; }
    put(v, k) { const r = new Req(this, this.transaction); k = this._key(v, k); if (k === undefined) { later(() => r._fail('DataError')); return r; } this._data.set(JSON.stringify(k), [k, v]); this.transaction._touch(); later(() => r._ok(k)); return r; }
    add(v, k) { const r = new Req(this, this.transaction); k = this._key(v, k); if (k === undefined || this._data.has(JSON.stringify(k))) { later(() => r._fail('ConstraintError')); return r; } this._data.set(JSON.stringify(k), [k, v]); this.transaction._touch(); later(() => r._ok(k)); return r; }
    get(q) { const r = new Req(this, this.transaction); let e = q instanceof KeyRange ? [...this._data.values()].filter(x => q.includes(x[0])).sort((a, b) => cmp(a[0], b[0]))[0] : this._data.get(JSON.stringify(q)); later(() => r._ok(e ? e[1] : undefined)); return r; }
    getKey(q) { const r = new Req(this, this.transaction); const e = [...this._data.values()].filter(x => inRange(q, x[0])).sort((a, b) => cmp(a[0], b[0]))[0]; later(() => r._ok(e ? e[0] : undefined)); return r; }
    getAll(q, n) { const r = new Req(this, this.transaction); const l = [...this._data.values()].filter(x => inRange(q, x[0])).sort((a, b) => cmp(a[0], b[0])).slice(0, n || Infinity).map(x => x[1]); later(() => r._ok(l)); return r; }
    getAllKeys(q, n) { const r = new Req(this, this.transaction); const l = [...this._data.values()].filter(x => inRange(q, x[0])).sort((a, b) => cmp(a[0], b[0])).slice(0, n || Infinity).map(x => x[0]); later(() => r._ok(l)); return r; }
    count(q) { const r = new Req(this, this.transaction); const n = [...this._data.values()].filter(x => inRange(q, x[0])).length; later(() => r._ok(n)); return r; }
    delete(q) { const r = new Req(this, this.transaction); for (const [s, e] of [...this._data]) if (inRange(q, e[0])) this._data.delete(s); this.transaction._touch(); later(() => r._ok(undefined)); return r; }
    clear() { const r = new Req(this, this.transaction); this._data.clear(); later(() => r._ok(undefined)); return r; }
    openCursor(q, d) { return cursorReq(this, this.transaction, [...this._data.values()].map(e => [e[0], e[1], e[0]]), q, d, false); }
    openKeyCursor(q, d) { return cursorReq(this, this.transaction, [...this._data.values()].map(e => [e[0], e[1], e[0]]), q, d, true); }
    index(n) { const d = this._def.indexes.get(n); if (!d) throw new DOMException_('No existe el índice ' + n, 'NotFoundError'); return new Index(this, n, d.keyPath, d.o); }
    createIndex(n, kp, o) { this._def.indexes.set(n, { keyPath: kp, o }); return new Index(this, n, kp, o); }
    deleteIndex(n) { this._def.indexes.delete(n); } }
  class Tx extends EventTarget_ { constructor(db, names, mode) { super(); this.db = db; this.mode = mode || 'readonly'; this._names = names; this.error = null; this.durability = 'default'; this._pending = 0; this._done = false; later(() => this._check()); }
    get objectStoreNames() { return Object.assign([...this._names], { contains: n => this._names.includes(n) }); }
    objectStore(n) { const d = this.db._d.stores.get(n); if (!d) throw new DOMException_('No existe el almacén ' + n, 'NotFoundError'); return new Store(d, this); }
    _touch() { this._last = B.now(); }
    _check() { if (this._done) return; addTimer(() => { if (this._done) return; this._done = true; this.dispatchEvent(new Event_('complete')); }, 4, [], false); }
    commit() {} abort() { if (this._done) return; this._done = true; this.dispatchEvent(new Event_('abort')); } }
  class DB extends EventTarget_ { constructor(name, d) { super(); this.name = name; this._d = d; this.version = d.version; }
    get objectStoreNames() { return Object.assign([...this._d.stores.keys()], { contains: n => this._d.stores.has(n), item: i => [...this._d.stores.keys()][i] }); }
    createObjectStore(n, o) { o = o || {}; const def = { name: n, keyPath: o.keyPath ?? null, autoIncrement: !!o.autoIncrement, data: new Map(), indexes: new Map(), seq: 0 }; this._d.stores.set(n, def); return new Store(def, this._vtx); }
    deleteObjectStore(n) { this._d.stores.delete(n); }
    transaction(names, mode) { names = typeof names === 'string' ? [names] : [...names]; for (const n of names) if (!this._d.stores.has(n)) throw new DOMException_('No existe el almacén ' + n, 'NotFoundError'); return new Tx(this, names, mode); }
    close() {} }
  const factory = {
    open(name, version) {
      const r = new Req(null, null);
      later(() => {
        let d = dbs.get(name); const old = d ? d.version : 0; if (!d) { d = { version: 0, stores: new Map() }; dbs.set(name, d); }
        const v = version === undefined ? Math.max(1, old) : +version;
        if (v < old) { r._fail('VersionError'); return; }
        const db = new DB(name, d);
        if (v > old) { d.version = v; db.version = v; const tx = new Tx(db, [...d.stores.keys()], 'versionchange'); db._vtx = tx; r.transaction = tx; r.result = db;
          const e = new Event_('upgradeneeded'); e.oldVersion = old; e.newVersion = v; r.dispatchEvent(e); r.transaction = null; }
        r._ok(db);
      });
      return r;
    },
    deleteDatabase(name) { const r = new Req(null, null); dbs.delete(name); later(() => r._ok(undefined)); return r; },
    databases() { return Promise.resolve([...dbs].map(([name, d]) => ({ name, version: d.version }))); },
    cmp,
  };
  for (const C of [Req]) for (const ev of ['success', 'error', 'upgradeneeded', 'blocked']) Object.defineProperty(C.prototype, 'on' + ev, { get() { return this['_on' + ev] || null; }, set(f) { this['_on' + ev] = f; }, configurable: true });
  for (const C of [Tx]) for (const ev of ['complete', 'abort', 'error']) Object.defineProperty(C.prototype, 'on' + ev, { get() { return this['_on' + ev] || null; }, set(f) { this['_on' + ev] = f; }, configurable: true });
  return { factory, KeyRange, Req, DB, Tx, Store, Index, Cursor };
})();
// Cache API en memoria (caches.open...)
const CacheStorage_ = (() => {
  const all = new Map(); const keyOf = r => typeof r === 'string' ? absURL(r) : r.url;
  class Cache { constructor() { this._m = new Map(); }
    match(r) { const v = this._m.get(keyOf(r)); return Promise.resolve(v ? v.clone() : undefined); }
    matchAll(r) { return Promise.resolve(r === undefined ? [...this._m.values()].map(v => v.clone()) : [this._m.get(keyOf(r))].filter(Boolean).map(v => v.clone())); }
    put(r, res) { this._m.set(keyOf(r), res); return Promise.resolve(); }
    add(r) { return fetch_(r).then(res => this.put(r, res)); } addAll(l) { return Promise.all(l.map(r => this.add(r))).then(() => {}); }
    delete(r) { return Promise.resolve(this._m.delete(keyOf(r))); }
    keys() { return Promise.resolve([...this._m.keys()].map(u => new Request_(u))); } }
  class CacheStorage { }
  const cs = Object.assign(Object.create(CacheStorage.prototype), { Cache, CacheStorage, open: n => { if (!all.has(n)) all.set(n, new Cache()); return Promise.resolve(all.get(n)); }, has: n => Promise.resolve(all.has(n)),
    delete: n => Promise.resolve(all.delete(n)), keys: () => Promise.resolve([...all.keys()]),
    match: async r => { for (const c of all.values()) { const v = await c.match(r); if (v) return v; } return undefined; } });
  return cs;
})();
// matchMedia: anchura/altura de la ventana real, tema claro, pantalla
function mqMatch(q) {
  const vw = B.vw || 1280, vh = B.vh || 800;
  return String(q).split(',').some(part => {
    let p = part.trim().toLowerCase(), neg = false; if (p.startsWith('not ')) { neg = true; p = p.slice(4); }
    const conds = p.replace(/^only\s+/, '').split(/\s+and\s+/); let ok = true;
    for (let c of conds) { c = c.trim(); if (!c) continue;
      if (c === 'screen' || c === 'all') continue; if (c === 'print' || c === 'speech') { ok = false; continue; }
      const rg = /^\(\s*(width|height)\s*(<=|>=|<|>|=)\s*([\d.]+)(px|r?em)?\s*\)$/.exec(c);
      if (rg) { const x = rg[1] === 'width' ? vw : vh, n = parseFloat(rg[3]) * (rg[4] && rg[4].endsWith('em') ? 16 : 1), o = rg[2]; ok = ok && (o === '<=' ? x <= n : o === '>=' ? x >= n : o === '<' ? x < n : o === '>' ? x > n : x === n); continue; }
      const m = /^\(\s*([a-z-]+)\s*(?::\s*([^)]+))?\)$/.exec(c); if (!m) { ok = false; continue; }
      const f = m[1], v = (m[2] || '').trim(), px = parseFloat(v) * (/em$/.test(v) ? 16 : 1);
      if (f === 'min-width') ok = ok && vw >= px; else if (f === 'max-width') ok = ok && vw <= px;
      else if (f === 'min-height') ok = ok && vh >= px; else if (f === 'max-height') ok = ok && vh <= px;
      else if (f === 'orientation') ok = ok && (v === 'landscape') === (vw >= vh);
      else if (f === 'prefers-color-scheme') ok = ok && v === (B.dark ? 'dark' : 'light');
      else if (f === 'prefers-reduced-motion' || f === 'prefers-contrast' || f === 'forced-colors' || f === 'inverted-colors') ok = ok && (v === 'no-preference' || v === 'none');
      else if (f === 'hover' || f === 'any-hover') ok = ok && v !== 'none';
      else if (f === 'pointer' || f === 'any-pointer') ok = ok && v === 'fine';
      else if (f === 'display-mode') ok = ok && v === 'browser';
      else if (f === 'min-resolution' || f === '-webkit-min-device-pixel-ratio' || f === 'min-device-pixel-ratio') ok = ok && px <= 1;
      else if (f === 'color') ok = ok && true; else ok = false; }
    return neg ? !ok : ok;
  });
}
const Observer = class { constructor(cb) { this._cb = cb; } observe() {} unobserve() {} disconnect() {} takeRecords() { return []; } };
class IntersectionObserver_ { constructor(cb) { this._cb = cb; } observe(el) { const cb = this._cb; addTimer(() => { try { cb([{ target: el, isIntersecting: true, intersectionRatio: 1, boundingClientRect: {}, intersectionRect: {}, rootBounds: null, time: B.now() }], this); } catch (e) { report(e); } }, 0); } unobserve() {} disconnect() {} takeRecords() { return []; } }

// ---------------- AbortController, MessageChannel, postMessage ----------------
class AbortSignal_ extends EventTarget_ {
  constructor() { super(); this.aborted = false; this.reason = undefined; }
  throwIfAborted() { if (this.aborted) throw this.reason; }
  _abort(r) { if (this.aborted) return; this.aborted = true; this.reason = r === undefined ? new DOMException_('signal is aborted without reason', 'AbortError') : r; const ev = new Event_('abort'); if (typeof this.onabort === 'function') try { this.onabort(ev); } catch (e) { report(e); } this.dispatchEvent(ev); }
  static abort(r) { const s = new AbortSignal_(); s._abort(r); return s; }
  static timeout(ms) { const s = new AbortSignal_(); addTimer(() => s._abort(new DOMException_('signal timed out', 'TimeoutError')), ms, [], false); return s; }
  static any(list) { const s = new AbortSignal_(); for (const x of list) { if (x.aborted) { s._abort(x.reason); break; } x.addEventListener('abort', () => s._abort(x.reason)); } return s; }
}
class AbortController_ { constructor() { this.signal = new AbortSignal_(); } abort(r) { this.signal._abort(r); } }
class MessageEvent_ extends Event_ { constructor(t, o) { super(t, o); o = o || {}; this.data = o.data; this.origin = o.origin || ''; this.source = o.source || null; this.ports = o.ports || []; this.lastEventId = ''; } }
class MessagePort_ extends EventTarget_ {
  constructor() { super(); this._other = null; this._q = []; this._started = false; }
  postMessage(d) { const o = this._other; if (!o) return; addTimer(() => { const ev = new MessageEvent_('message', { data: d }); if (typeof o.onmessage === 'function') try { o.onmessage(ev); } catch (e) { report(e); } o.dispatchEvent(ev); }, 0, [], false); }
  start() {} close() { this._other = null; }
}
class MessageChannel_ { constructor() { this.port1 = new MessagePort_(); this.port2 = new MessagePort_(); this.port1._other = this.port2; this.port2._other = this.port1; } }
function winPostMessage(d, origin) { addTimer(() => { const ev = new MessageEvent_('message', { data: d, origin: origin_(), source: G }); if (typeof G.onmessage === 'function') try { G.onmessage(ev); } catch (e) { report(e); } G._fire(ev); }, 0, [], false); }

// ---------------- Vídeo por streaming: MediaSource, SourceBuffer y <video>/<audio> ----------------
// Bega solo reproduce MP4 con H.264 (avc1) y AAC-LC (mp4a.40.2): lo dice tal cual en isTypeSupported y
// canPlayType, así las webs (YouTube incluida) eligen esos formatos. Los datos van al reproductor de
// web.c/video.c; el estado (tiempo, pausa, esperas) se lee de él y se convierte en eventos.
class DOMException_ extends Error { constructor(m, n) { super(m || ''); this.name = n || 'Error'; this.message = m || ''; this.code = 0; } }
function codecOK(c) { c = c.trim().toLowerCase(); return /^avc[13]\.(42|4d|58|64)[0-9a-f]{4}$/.test(c) || c === 'avc1' || c === 'mp4a.40.2' || c === 'mp4a.40' || c === 'mp4a'; }
// Lo que Bega decodifica con soltura: hasta 1280×720 a 30 imágenes por segundo (así la web elige esa calidad)
function sizeOK(t) {
  const g = k => { const m = new RegExp('(?:^|;)\\s*' + k + '\\s*=\\s*"?([0-9.]+)', 'i').exec(t); return m ? +m[1] : 0; };
  const w = g('width'), h = g('height'), f = g('framerate');
  return !(w > 1280 || h > 720 || f > 31);
}
function typeOK(t) {
  t = String(t || '').trim(); const m0 = /^(video|audio)\/mp4\s*(;|$)/i.exec(t); if (!m0) return 0;
  if (!sizeOK(t)) return 0;
  const m = /codecs\s*=\s*"?([^";]*)"?/i.exec(t); if (!m) return 1;
  return m[1].split(',').every(codecOK) ? 2 : 0;
}
class TimeRanges_ { constructor(a) { this._a = a || []; } get length() { return this._a.length >> 1; }
  start(i) { if (i >= this.length) throw new DOMException_('index', 'IndexSizeError'); return this._a[2 * i]; } end(i) { if (i >= this.length) throw new DOMException_('index', 'IndexSizeError'); return this._a[2 * i + 1]; } }
const blobs = new Map(); let blobN = 1; const medias = new Set();
function copyBytes(d) {
  if (d instanceof ArrayBuffer) return d.slice(0);
  if (d && d.buffer instanceof ArrayBuffer) return d.buffer.slice(d.byteOffset, d.byteOffset + d.byteLength);
  throw new TypeError('appendBuffer: datos no válidos');
}
class SourceBuffer_ extends EventTarget_ {
  constructor(ms, kind, type) { super(); this._ms = ms; this._k = kind; this._t = type; this.updating = false; this.mode = 'segments'; this._off = 0; this.appendWindowStart = 0; this.appendWindowEnd = Infinity; this.audioTracks = []; this.videoTracks = []; this.textTracks = []; this._init = false; }
  get timestampOffset() { return this._off; } set timestampOffset(v) { this._off = +v || 0; B.mse('offset', this._k, this._off); }
  get buffered() { return new TimeRanges_(this._ms._attached ? B.mse('buffered', this._k) || [] : []); }
  _done(evs) { addTimer(() => { this.updating = false; for (const e of evs) this.dispatchEvent(new Event_(e)); this._ms._changed(); }, 0); }
  appendBuffer(d) {
    if (!this._ms.sourceBuffers.includes(this)) throw new DOMException_('El SourceBuffer ya no está', 'InvalidStateError');
    if (this.updating) throw new DOMException_('El SourceBuffer está ocupado', 'InvalidStateError');
    if (this._ms.readyState === 'ended') { this._ms.readyState = 'open'; B.media('eos', 0); this._ms.dispatchEvent(new Event_('sourceopen')); }
    const bytes = copyBytes(d);
    this.updating = true; this.dispatchEvent(new Event_('updatestart'));
    const r = B.mse_append(this._k, bytes);
    if (r < 0) { this._done(['error', 'updateend']); addTimer(() => this._ms.endOfStream('decode'), 0); return; }
    this._init = true; this._done(['update', 'updateend']);
  }
  appendBufferAsync(d) { return new Promise((res, rej) => { const f = () => { this.removeEventListener('updateend', f); res(); }; this.addEventListener('updateend', f); try { this.appendBuffer(d); } catch (e) { rej(e); } }); }
  remove(s, e) {
    if (this.updating) throw new DOMException_('El SourceBuffer está ocupado', 'InvalidStateError');
    this.updating = true; this.dispatchEvent(new Event_('updatestart'));
    B.mse('remove', this._k, +s || 0, e === Infinity || e > 1e12 ? 1e15 : +e);
    this._done(['update', 'updateend']);
  }
  abort() { B.mse('abort', this._k); if (this.updating) { this.updating = false; this.dispatchEvent(new Event_('abort')); this.dispatchEvent(new Event_('updateend')); } }
  changeType(t) { if (!typeOK(t)) throw new DOMException_('Formato no admitido', 'NotSupportedError'); this._t = t; }
}
for (const ev of ['updatestart', 'update', 'updateend', 'error', 'abort']) Object.defineProperty(SourceBuffer_.prototype, 'on' + ev, { get() { return this['_on' + ev] || null; }, set(f) { this['_on' + ev] = f; }, configurable: true });
class MediaSource_ extends EventTarget_ {
  constructor() { super(); this.readyState = 'closed'; this.sourceBuffers = []; this.activeSourceBuffers = []; this._d = NaN; this._attached = false; this._el = null; }
  static isTypeSupported(t) { return typeOK(t) === 2 || (typeOK(t) === 1 && !/codecs/i.test(t)); }
  get duration() { return this._d; }
  set duration(v) { v = +v; if (this.readyState !== 'open') throw new DOMException_('MediaSource cerrada', 'InvalidStateError'); this._d = v; if (this._attached) B.media('duration', v === Infinity ? 2e9 : v); if (this._el) this._el._ev('durationchange'); }
  addSourceBuffer(t) {
    if (!typeOK(t)) throw new DOMException_('Formato no admitido: ' + t, 'NotSupportedError');
    if (this.readyState !== 'open') throw new DOMException_('MediaSource cerrada', 'InvalidStateError');
    const k = /^\s*audio/i.test(t) ? 2 : 1;
    if (this.sourceBuffers.some(s => s._k === k)) throw new DOMException_('Solo un SourceBuffer de cada tipo', 'QuotaExceededError');
    const sb = new SourceBuffer_(this, k, t); this.sourceBuffers.push(sb); this.activeSourceBuffers.push(sb);
    addTimer(() => { this.sourceBuffers.dispatchEvent && 0; }, 0);
    return sb;
  }
  removeSourceBuffer(sb) { const i = this.sourceBuffers.indexOf(sb); if (i < 0) throw new DOMException_('No es de esta MediaSource', 'NotFoundError'); this.sourceBuffers.splice(i, 1); const j = this.activeSourceBuffers.indexOf(sb); if (j >= 0) this.activeSourceBuffers.splice(j, 1); }
  endOfStream(err) {
    if (this.readyState !== 'open') return;
    this.readyState = 'ended';
    if (this._attached) { if (!err) { const b = this._bufEnd(); if (b > 0 && (isNaN(this._d) || b > this._d)) { this._d = b; B.media('duration', b); } } B.media('eos', 1); }
    this.dispatchEvent(new Event_('sourceended'));
    if (err && this._el) { this._el.error = { code: 3, message: 'Error al decodificar' }; this._el._ev('error'); }
  }
  setLiveSeekableRange() {} clearLiveSeekableRange() {}
  _bufEnd() { let e = 0; for (const s of this.sourceBuffers) { const r = s.buffered; if (r.length) e = Math.max(e, r.end(r.length - 1)); } return e; }
  _changed() { if (this._el) this._el._poll(true); }
  _attach(el) { this._el = el; this._attached = true; B.mse_open(); this.readyState = 'open'; addTimer(() => this.dispatchEvent(new Event_('sourceopen')), 0); }
  _detach() { if (!this._attached) return; this._attached = false; this.readyState = 'closed'; B.media('close'); this.sourceBuffers.length = 0; this.activeSourceBuffers.length = 0; this.dispatchEvent(new Event_('sourceclose')); }
}
MediaSource_.canConstructInDedicatedWorker = false;
for (const ev of ['sourceopen', 'sourceended', 'sourceclose']) Object.defineProperty(MediaSource_.prototype, 'on' + ev, { get() { return this['_on' + ev] || null; }, set(f) { this['_on' + ev] = f; }, configurable: true });
const isMedia = el => el.localName === 'video' || el.localName === 'audio';
// Propiedades de <video>/<audio>
const MP = {
  src: { get() { if (this._blob) return this._blob; const v = this.getAttribute('src'); return v == null ? '' : absURL(v); },
         set(v) { v = String(v); if (isMedia(this)) { this._setSrc(blobs.get(v) || null, v); } else this.setAttribute('src', v); } },
  srcObject: { get() { return this._ms || null; }, set(v) { if (isMedia(this)) this._setSrc(v instanceof MediaSource_ ? v : null, v ? 'blob:bega-mse-' + (blobN++) : ''); } },
  currentSrc: { get() { return this.src; } },
  currentTime: { get() { const s = this._state(); return s ? s[0] : this._ct || 0; },
    set(v) { v = +v || 0; if (this._ms && this._ms._attached) { B.media('seek', v); this.seeking = true; this._seekTo = v; this._ev('seeking'); this._poll(true); } else this._ct = v; } },
  duration: { get() { const m = this._ms; if (!m) return NaN; if (!isNaN(m._d)) return m._d; const s = this._state(); return s && s[6] > 0 ? s[6] : NaN; } },
  paused: { get() { const s = this._state(); return s ? s[1] > 0 : this._paused !== false; } },
  ended: { get() { const s = this._state(); return !!(s && s[5] > 0); } },
  readyState: { get() { return this._rs || 0; } },
  networkState: { get() { return this._ms ? 2 : 0; } },
  videoWidth: { get() { const s = this._state(); return s ? s[2] : 0; } }, videoHeight: { get() { const s = this._state(); return s ? s[3] : 0; } },
  buffered: { get() { const m = this._ms; if (!m || !m._attached) return new TimeRanges_([]); const v = m.sourceBuffers.find(s => s._k === 1) || m.sourceBuffers[0]; return v ? v.buffered : new TimeRanges_([]); } },
  seekable: { get() { const d = this.duration; return new TimeRanges_(isNaN(d) ? [] : [0, d === Infinity ? this._ms._bufEnd() : d]); } },
  played: { get() { return new TimeRanges_([]); } },
  volume: { get() { return this._vol ?? 1; }, set(v) { this._vol = Math.max(0, Math.min(1, +v)); this._ev('volumechange'); } },
  muted: { get() { return !!this._muted; }, set(v) { this._muted = !!v; this._ev('volumechange'); } },
  playbackRate: { get() { return this._rate ?? 1; }, set(v) { this._rate = +v || 1; this._ev('ratechange'); } },
  defaultPlaybackRate: { get() { return 1; }, set(v) {} },
  preservesPitch: { get() { return true; }, set(v) {} },
  autoplay: { get() { return this.hasAttribute('autoplay'); }, set(v) { this.toggleAttribute('autoplay', !!v); } },
  loop: { get() { return this.hasAttribute('loop'); }, set(v) { this.toggleAttribute('loop', !!v); } },
  controls: { get() { return this.hasAttribute('controls'); }, set(v) { this.toggleAttribute('controls', !!v); } },
  playsInline: { get() { return this.hasAttribute('playsinline'); }, set(v) { this.toggleAttribute('playsinline', !!v); } },
  preload: { get() { return this.getAttribute('preload') || 'auto'; }, set(v) { this.setAttribute('preload', v); } },
  poster: { get() { const v = this.getAttribute('poster'); return v == null ? '' : absURL(v); }, set(v) { this.setAttribute('poster', v); } },
  crossOrigin: { get() { return this.getAttribute('crossorigin'); }, set(v) { if (v == null) this.removeAttribute('crossorigin'); else this.setAttribute('crossorigin', v); } },
  disableRemotePlayback: { get() { return true; }, set(v) {} },
  textTracks: { get() { return this._tt || (this._tt = Object.assign(new EventTarget_(), { length: 0, getTrackById: () => null, [Symbol.iterator]: function* () {} })); } },
  audioTracks: { get() { return Object.assign([], { getTrackById: () => null, addEventListener() {}, removeEventListener() {} }); } },
  videoTracks: { get() { return Object.assign([], { getTrackById: () => null, addEventListener() {}, removeEventListener() {} }); } },
  mediaKeys: { get() { return null; } }, sinkId: { get() { return ''; } },
  remote: { get() { return { state: 'disconnected', watchAvailability: () => Promise.reject(new DOMException_('No', 'NotSupportedError')), cancelWatchAvailability: () => Promise.resolve(), prompt: () => Promise.reject(new DOMException_('No', 'NotSupportedError')) }; } },
  webkitDecodedFrameCount: { get() { return this._frames || 0; } }, webkitDroppedFrameCount: { get() { return 0; } },
};
for (const k of Object.keys(MP)) Object.defineProperty(Element_.prototype, k, Object.assign({ configurable: true }, MP[k]));
Object.assign(Element_.prototype, {
  _ev(t) { this.dispatchEvent(new Event_(t)); },
  _state() { return this._ms && this._ms._attached ? (this._st = B.media() || this._st) : null; },
  _setSrc(ms, url) {
    if (this._ms) { this._ms._detach(); this._ms = null; }
    this._blob = url || ''; this._rs = 0; this.seeking = false; this.error = null; this._prev = null;
    if (ms) { this._ms = ms; medias.add(this); ms._attach(this); this.setAttribute('src', url); this._ev('loadstart'); }
    else { medias.delete(this); if (url) this.setAttribute('src', url); else this.removeAttribute('src'); this._ev('emptied'); }
  },
  canPlayType(t) { const r = typeOK(t); return r === 2 ? 'probably' : r === 1 && !/codecs/i.test(t) ? 'maybe' : ''; },
  load() { if (this._ms) this._ms._detach(); this._ms = null; this._blob = ''; this._ev('emptied'); },
  play() {
    if (this._ms && this._ms._attached) { const was = this.paused; B.media('play'); if (was) this._ev('play'); this._poll(true); return Promise.resolve(); }
    this._paused = false; this._ev('play'); return Promise.resolve();
  },
  pause() { if (this._ms && this._ms._attached) { const was = !this.paused; B.media('pause'); if (was) { this._ev('pause'); } this._poll(true); return; } if (this._paused === false) { this._paused = true; this._ev('pause'); } },
  fastSeek(t) { this.currentTime = t; },
  getVideoPlaybackQuality() { return { totalVideoFrames: this._frames || 0, droppedVideoFrames: 0, corruptedVideoFrames: 0, creationTime: B.now() - t0 }; },
  requestVideoFrameCallback(cb) { return addTimer(() => { try { cb(B.now() - t0, { mediaTime: this.currentTime, presentedFrames: this._frames || 0, width: this.videoWidth, height: this.videoHeight }); } catch (e) { report(e); } }, 33, [], false); },
  cancelVideoFrameCallback(id) { clearTimer(id); },
  addTextTrack() { return { mode: 'disabled', cues: [], addCue() {}, removeCue() {}, addEventListener() {} }; },
  setMediaKeys() { return Promise.reject(new DOMException_('Bega no tiene DRM', 'NotSupportedError')); },
  setSinkId() { return Promise.resolve(); },
  captureStream: undefined,
  // Convierte los cambios del reproductor en eventos, como un navegador
  _poll(force) {
    if (!this._ms || !this._ms._attached) return;
    const s = B.media(); if (!s) return; this._st = s;
    const p = this._prev || [0, 1, 0, 0, 0, 0, 0, 0], now = B.now();
    const hasInit = this._ms.sourceBuffers.some(b => b._init);
    let rs = !hasInit ? 0 : !s[7] ? 1 : s[4] ? 2 : 4;
    if (this.seeking) rs = Math.min(rs, 1);
    const old = this._rs || 0; this._rs = rs;
    if (old < 1 && rs >= 1) { this._ev('durationchange'); this._ev('loadedmetadata'); }
    if (old < 2 && rs >= 2) this._ev('loadeddata');
    if (s[2] !== p[2] || s[3] !== p[3]) { if (s[2]) this._ev('resize'); }
    if (this.seeking && !s[4]) { this.seeking = false; this._rs = rs = s[7] ? 4 : 1; this._ev('timeupdate'); this._ev('seeked'); }
    if (old < 3 && rs >= 3) { this._ev('canplay'); this._ev('canplaythrough'); }
    if (!s[1] && s[4] && !p[4]) this._ev('waiting');
    if (!s[1] && !s[4] && (p[4] || p[1] || !this._playing)) { this._playing = true; this._ev('playing'); }
    if (s[1]) this._playing = false;
    if (s[1] && !p[1] && !s[5] && !this._pauseSent) {}
    if (s[5] && !p[5]) { this._ev('timeupdate'); if (this.loop) { this.currentTime = 0; this.play(); } else { this._ev('pause'); this._ev('ended'); } }
    if (!s[1] && !s[4] && (force || now - (this._tu || 0) >= 250)) { this._tu = now; this._frames = (this._frames || 0) + Math.round((s[0] - (p[0] || 0)) * 30); this._ev('timeupdate'); }
    this._prev = s;
  },
});
for (const ev of ['loadstart', 'loadedmetadata', 'loadeddata', 'canplay', 'canplaythrough', 'playing', 'waiting', 'seeking', 'seeked', 'ended', 'durationchange', 'timeupdate', 'play', 'pause', 'ratechange', 'volumechange', 'emptied', 'stalled', 'suspend', 'progress', 'abort', 'encrypted', 'enterpictureinpicture', 'leavepictureinpicture']) {
  if (!Object.getOwnPropertyDescriptor(EventTarget_.prototype, 'on' + ev)) Object.defineProperty(EventTarget_.prototype, 'on' + ev, { get() { return this['_on' + ev] || null; }, set(f) { this['_on' + ev] = f; }, configurable: true });
}
function mediaTick() { for (const el of medias) try { el._poll(false); } catch (e) { report(e); } }

const W = G;
const props = {
  window: G, self: G, top: G, parent: G, frames: G, globalThis: G, document,
  navigator: { plugins: new PluginArray_(), mimeTypes: new MimeTypeArray_(), pdfViewerEnabled: false, userAgent: 'Mozilla/5.0 (Bega OS; BegaWeb) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0 Safari/537.36', language: 'es-ES', languages: ['es-ES', 'es'], platform: 'Bega', vendor: 'Bega', cookieEnabled: true, onLine: true, hardwareConcurrency: 4, maxTouchPoints: 0, doNotTrack: '1',
    sendBeacon: () => true, clipboard: { writeText: () => Promise.resolve(), readText: () => Promise.resolve('') }, userAgentData: { brands: [], mobile: false, platform: 'Bega' }, permissions: { query: () => Promise.resolve({ state: 'denied' }) },
    mediaCapabilities: { decodingInfo: c => { const v = c && c.video, a = c && c.audio; let ok = true, smooth = true;
      if (v) { ok = typeOK(v.contentType) === 2; if ((v.width || 0) > 1280 || (v.height || 0) > 720 || (v.framerate || 0) > 31) smooth = false; }
      if (a) ok = ok && typeOK(a.contentType) === 2;
      return Promise.resolve({ supported: ok, smooth: ok && smooth, powerEfficient: false }); },
      encodingInfo: () => Promise.resolve({ supported: false, smooth: false, powerEfficient: false }) } },
  location: loc, history: { length: 1, state: null, pushState(s, t, u) { this.state = s; if (u) B.url = absURL(u); }, replaceState(s, t, u) { this.state = s; if (u) B.url = absURL(u); }, back() {}, forward() {}, go() {} },
  screen: { width: 1920, height: 1080, availWidth: 1920, availHeight: 1080, colorDepth: 24, pixelDepth: 24, orientation: { type: 'landscape-primary', angle: 0 } },
  innerWidth: B.vw || 1280, innerHeight: B.vh || 800, outerWidth: B.vw || 1280, outerHeight: (B.vh || 800) + 80, devicePixelRatio: 1, scrollX: 0, scrollY: 0, pageXOffset: 0, pageYOffset: 0,
  localStorage: pstore(), sessionStorage: store(),
  setTimeout: (f, ms, ...a) => addTimer(f, ms, a, false), setInterval: (f, ms, ...a) => addTimer(f, ms, a, true),
  clearTimeout: clearTimer, clearInterval: clearTimer,
  requestAnimationFrame: f => addTimer(() => f(B.now()), 16, [], false), cancelAnimationFrame: clearTimer,
  requestIdleCallback: f => addTimer(() => f({ didTimeout: false, timeRemaining: () => 10 }), 1, [], false), cancelIdleCallback: clearTimer,
  queueMicrotask: f => { NPromise.resolve().then(f); },
  alert: m => B.notify(String(m)), confirm: m => { B.notify(String(m)); return true; }, prompt: () => null, print() {}, open: u => { if (u) B.nav(absURL(u)); return null; }, close() {}, focus() {}, blur() {}, stop() {},
  scrollTo() {}, scrollBy() {}, scroll() {}, moveTo() {}, resizeTo() {},
  getComputedStyle: el => new Proxy({}, { get(t, k) { if (k === 'getPropertyValue') return p => el && el.style ? el.style.getPropertyValue(p) : ''; if (k === 'display') return el && el.hidden ? 'none' : 'block'; if (k === 'visibility') return 'visible'; return el && el.style ? el.style[k] || '' : ''; } }),
  matchMedia: q => ({ matches: mqMatch(q), media: q, addListener() {}, removeListener() {}, addEventListener() {}, removeEventListener() {}, onchange: null }),
  console: { log: (...a) => B.log(a.map(fmt).join(' ')), info: (...a) => B.log(a.map(fmt).join(' ')), warn: (...a) => B.log('⚠ ' + a.map(fmt).join(' ')), error: (...a) => B.log('✖ ' + a.map(fmt).join(' ')), debug() {}, trace() {}, table: (...a) => B.log(a.map(fmt).join(' ')), group() {}, groupCollapsed() {}, groupEnd() {}, time() {}, timeEnd() {}, assert() {}, dir: (...a) => B.log(a.map(fmt).join(' ')), count() {} },
  performance: perf_,
  fetch: fetch_, XMLHttpRequest: XHR_, Headers: Headers_, Response: Response_, Request: Request_,
  URL: URL_, URLSearchParams: URLSearchParams_, Event: Event_, CustomEvent: CustomEvent_, MouseEvent: MouseEvent_, KeyboardEvent: KeyboardEvent_, FocusEvent: Event_, InputEvent: Event_, PointerEvent: MouseEvent_, TouchEvent: Event_, UIEvent: Event_, ErrorEvent: Event_, PopStateEvent: Event_, HashChangeEvent: Event_, MessageEvent: MessageEvent_, CloseEvent: CloseEvent_, StorageEvent: Event_, AnimationEvent: Event_, TransitionEvent: Event_, PageTransitionEvent: Event_, ProgressEvent: Event_,
  EventTarget: EventTarget_, Node: Node_, Element: Element_, ...HCLS, ...SCLS, ShadowRoot: ShadowRoot_, Text: Text_, Comment: Comment_, CharacterData: CharacterData_, DocumentType: DocumentType_, PromiseRejectionEvent: class PromiseRejectionEvent extends Event_ { constructor(t, i) { super(t, i); this.promise = i && i.promise; this.reason = i && i.reason; } }, DocumentFragment: Fragment_, Document: Document_, HTMLDocument: Document_,
  DOMStringMap: DOMStringMap_, FontFace: class { constructor(f, src, d) { this.family = f; this.status = 'loaded'; this.loaded = Promise.resolve(this); Object.assign(this, d || {}); } load() { return Promise.resolve(this); } },
  NodeList: ListCtor('NodeList'), HTMLCollection: ListCtor('HTMLCollection'), DOMParser: class { parseFromString(s, type) { const d = new Document_(); s = String(s); if (!/xml/i.test(type || '') && !/<body[\s>]/i.test(s)) s = '<html><head></head><body>' + s.replace(/<\/?(html|body)[^>]*>/gi, '') + '</body></html>'; parseInto(d, s); return d; } }, XMLSerializer: class { serializeToString(n) { return ser(n); } },
  Image: class extends Element_ { constructor(w, h) { super('img'); if (w) this.setAttribute('width', w); if (h) this.setAttribute('height', h); } },
  Audio: class extends Element_ { constructor(u) { super('audio'); if (u) this.setAttribute('src', u); } },
  MutationObserver: MutationObserver_, WebKitMutationObserver: MutationObserver_, MutationRecord: Object, ResizeObserver: ResizeObserver_, Path2D: Path2D_, WebSocket: WebSocket_, Worker: Worker_, SharedWorker: Worker_, CSSStyleSheet: CSSStyleSheet_, CSSRule: CSSRule_, CSSStyleRule: CSSRule_, CSSMediaRule: CSSRule_, StyleSheet: CSSStyleSheet_, Intl: G.Intl, indexedDB: IDB.factory, caches: CacheStorage_, Cache: CacheStorage_.Cache, CacheStorage: CacheStorage_.CacheStorage, IDBKeyRange: IDB.KeyRange, IDBRequest: IDB.Req, IDBOpenDBRequest: IDB.Req, IDBDatabase: IDB.DB, IDBTransaction: IDB.Tx, IDBObjectStore: IDB.Store, IDBIndex: IDB.Index, IDBCursor: IDB.Cursor, IDBCursorWithValue: IDB.Cursor, PerformanceObserver: Object.assign(Observer, { supportedEntryTypes: [] }), IntersectionObserver: IntersectionObserver_,
  ImageData: ImageData_, CanvasRenderingContext2D: CanvasRenderingContext2D_, CanvasGradient: CanvasGradient_, CanvasPattern: CanvasPattern_, Path2D: Path2D_, OffscreenCanvas: OffscreenCanvas_, createImageBitmap: (x) => Promise.resolve({ width: (x && (x.naturalWidth || x.width)) || 0, height: (x && (x.naturalHeight || x.height)) || 0, _bmp: x, close() {} }), WebGLRenderingContext: class WebGLRenderingContext {}, WebGL2RenderingContext: class WebGL2RenderingContext {},
  WebAssembly: WA, PerformanceEntry: perf_.PerformanceEntry, PerformanceMark: perf_.PerformanceMark, PerformanceMeasure: perf_.PerformanceMeasure, Window: Window_, WindowProperties: Object,
  customElements: customElements_, CustomElementRegistry: class CustomElementRegistry {},
  CSS: { supports: () => false, escape: s => String(s).replace(/([^\w-])/g, '\\$1') },
  Blob: Blob_, File: class extends Blob_ { constructor(p, n, o) { super(p, o); this.name = n; this.lastModified = Date.now(); } }, ReadableStream: ReadableStream_,
  MediaSource: MediaSource_, ManagedMediaSource: undefined, SourceBuffer: SourceBuffer_, TimeRanges: TimeRanges_, DOMException: DOMException_,
  FormData: class { constructor(f) { this._l = []; if (f && f.querySelectorAll) for (const i of f.querySelectorAll('input[name],select[name],textarea[name]')) { const t = i.getAttribute('type'); if ((t === 'checkbox' || t === 'radio') && !i.checked) continue; this._l.push([i.getAttribute('name'), i.value]); } } append(k, v) { this._l.push([String(k), v]); } set(k, v) { this.delete(k); this._l.push([String(k), v]); } delete(k) { this._l = this._l.filter(x => x[0] !== k); } has(k) { return this._l.some(x => x[0] === k); } get(k) { const e = this._l.find(x => x[0] === k); return e ? e[1] : null; } getAll(k) { return this._l.filter(x => x[0] === k).map(x => x[1]); } entries() { return this._l[Symbol.iterator](); } keys() { return this._l.map(x => x[0])[Symbol.iterator](); } values() { return this._l.map(x => x[1])[Symbol.iterator](); } forEach(f) { this._l.forEach(x => f(x[1], x[0], this)); } [Symbol.iterator]() { return this._l[Symbol.iterator](); } },
  AbortController: AbortController_, AbortSignal: AbortSignal_, MessageChannel: MessageChannel_, MessagePort: MessagePort_, postMessage: winPostMessage,
  TextEncoder: TextEncoder_, PluginArray: PluginArray_, MimeTypeArray: MimeTypeArray_, Plugin: class Plugin {}, MimeType: class MimeType {}, Crypto: class Crypto {}, SubtleCrypto: class SubtleCrypto {},
  TextDecoder: TextDecoder_,
  atob: s => { const c = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/'; s = String(s).replace(/[^A-Za-z0-9+/]/g, ''); let o = '', b = 0, n = 0; for (const ch of s) { b = b << 6 | c.indexOf(ch); n += 6; if (n >= 8) { n -= 8; o += String.fromCharCode(b >> n & 255); } } return o; },
  btoa: s => { const c = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/'; s = String(s); let o = ''; for (let i = 0; i < s.length; i += 3) { const a = s.charCodeAt(i), b = s.charCodeAt(i + 1), d = s.charCodeAt(i + 2); const v = a << 16 | (b || 0) << 8 | (d || 0); o += c[v >> 18 & 63] + c[v >> 12 & 63] + (i + 1 < s.length ? c[v >> 6 & 63] : '=') + (i + 2 < s.length ? c[v & 63] : '='); } return o; },
  crypto: crypto_,
  structuredClone: v => sclone(v, new Map()),
  getSelection: () => ({ toString: () => '', removeAllRanges() {}, addRange() {}, rangeCount: 0 }),
  origin: '', isSecureContext: true, name: '', status: '', closed: false, length: 0, opener: null, frameElement: null, onload: null, onerror: null,
};
const t0 = B.now();
function fmt(v) { if (typeof v === 'string') return v; if (v instanceof Error || (v && typeof v === 'object' && typeof v.message === 'string' && typeof v.stack === 'string')) return (v.name || 'Error') + ': ' + v.message + (v.stack ? '\n' + String(v.stack).split('\n').slice(0, 4).join('\n') : ''); if (v instanceof Element_) return '<' + v.localName + '>'; try { return JSON.stringify(v); } catch (e) { return String(v); } }
for (const k of Object.keys(props)) { try { Object.defineProperty(G, k, { value: props[k], writable: true, configurable: true }); } catch (e) {} }
G.addEventListener = (t, f, o) => EventTarget_.prototype.addEventListener.call(G, t, f, o);
G.removeEventListener = (t, f) => EventTarget_.prototype.removeEventListener.call(G, t, f);
G.dispatchEvent = function (ev) { ev.target = G; G._fire(ev); return !ev.defaultPrevented; }; G._fire = EventTarget_.prototype._fire;

// ---------------- acciones por defecto (enlaces, formularios) ----------------
// llavero de Bega: avisar de la contraseña que se envía (Bega pregunta si guardarla)
const kcTy = i => String(i.getAttribute('type') || 'text').toLowerCase();
const kcUserish = i => /user|login|mail|usuari|nom|account|ident|niu|dni/i.test((i.getAttribute('name') || '') + ' ' + (i.getAttribute('id') || '') + ' ' + (i.getAttribute('autocomplete') || ''));
const kcText = i => ['text', 'email', 'tel', ''].includes(kcTy(i));
function begaCred(root) {
  try {
    const ins = Array.from((root || document).querySelectorAll('input'));
    const pw = ins.find(i => kcTy(i) === 'password' && i.value);
    const texts = ins.filter(i => kcText(i) && i.value);
    const u = ((texts.find(kcUserish) || texts[0]) || {}).value || '';
    if (pw) B.notify('\u0001cr:' + String(u).slice(0, 63) + '\u0002' + pw.value);
    else if (u) B.notify('\u0001cu:' + String(u).slice(0, 63));
  } catch (e) {}
}
G.__bega_fill = function (u, p) {
  let n = 0;
  const set = (i, v) => { if (i.__begaF || i.value || i.hasAttribute('disabled') || i.hasAttribute('readonly')) return; i.__begaF = 1; i.value = v; try { i.dispatchEvent(new Event_('input', { bubbles: true })); i.dispatchEvent(new Event_('change', { bubbles: true })); } catch (e) {} };
  const go = () => {
    try {
      const ins = Array.from(document.querySelectorAll('input'));
      const pws = ins.filter(i => kcTy(i) === 'password');
      let un = ins.find(i => kcText(i) && kcUserish(i));
      if (pws.length === 1 && !/new-password/.test(pws[0].getAttribute('autocomplete') || '')) {
        set(pws[0], p);
        if (!un) { const k = ins.indexOf(pws[0]); for (let j = k - 1; j >= 0; j--) if (kcText(ins[j])) { un = ins[j]; break; } }
      }
      if (un && u && pws.length <= 1) set(un, u);
    } catch (e) {}
    if (++n < 40) setTimeout(go, 800);       // los inicios de sesión que enseñan la contraseña después (Microsoft)
  };
  go(); return 1;
};
function formSubmit(f, withEvent, sb) {
  begaCred(f);
  if (withEvent) { const ev = new Event_('submit', { bubbles: true, cancelable: true }); ev.submitter = sb || null; if (!f.dispatchEvent(ev)) return; }
  const pairs = f.querySelectorAll('input[name],select[name],textarea[name]').filter(i => !i.hasAttribute('disabled') && !['checkbox', 'radio', 'submit', 'button', 'image', 'reset', 'file'].includes(i.getAttribute('type')) || ((i.getAttribute('type') === 'checkbox' || i.getAttribute('type') === 'radio') && i.checked)).map(i => [i.getAttribute('name'), i.value]);
  if (sb && sb.getAttribute('name')) pairs.push([sb.getAttribute('name'), sb.getAttribute('value') || '']);
  const q = pairs.map(([k, v]) => encodeURIComponent(k).replace(/%20/g, '+') + '=' + encodeURIComponent(v).replace(/%20/g, '+')).join('&');
  const act = absURL((sb && sb.getAttribute('formaction')) || f.getAttribute('action') || B.url.replace(/#.*$/, ''));
  const meth = String((sb && sb.getAttribute('formmethod')) || f.getAttribute('method') || 'get').toLowerCase();
  if (meth === 'dialog') return;
  if (meth === 'post' && B.navpost) { B.navpost(act, q); return; }
  B.nav(act.replace(/[?#].*$/, '') + '?' + q);
}

function defaultAction(el) {
  for (let n = el; n && n.nodeType === 1; n = n.parentNode) {
    if (n.localName === 'a' && n.getAttribute('href')) { const h = n.getAttribute('href'); if (!h.startsWith('javascript:') && h !== '#') B.nav(absURL(h)); return; }
    // solo los botones de enviar envían el formulario: un clic en un campo o en cualquier otra cosa de dentro, no
    const ty = String(n.getAttribute('type') || (n.localName === 'button' ? 'submit' : '')).toLowerCase();
    if ((n.localName === 'button' && ty === 'submit') || (n.localName === 'input' && (ty === 'submit' || ty === 'image'))) {
      const fid = n.getAttribute('form'), f = (fid && document.getElementById(fid)) || n.closest('form'); if (!f) return;
      formSubmit(f, true, n); return;
    }
    if (n.localName === 'form' || n.localName === 'button' || n.localName === 'input' || n.localName === 'label') return;
  }
}

// ---------------- API para el C ----------------
G.__bega_load = function (html) {
  document = new Document_(); props.document = document; G.document = document; curScript = null; timers = []; clickMap.clear(); clickId = 1; moRegs.length = 0; moWith.clear(); moPending = false;
  parseInto(document, html);
  // asegurar <html><head><body>
  let h = document.documentElement;
  if (!h || h.localName !== 'html') { const nh = new Element_('html'); const kids = document.childNodes.slice(); document.childNodes = []; for (const k of kids) { k.parentNode = null; nh.appendChild(k); } document.appendChild(nh); h = nh; }
  if (!document.head) { const hd = new Element_('head'); h.insertBefore(hd, h.firstChild); }
  if (!document.body) { const bd = new Element_('body'); for (const k of h.childNodes.slice()) if (k !== document.head) bd.appendChild(k); h.appendChild(bd); }
  { const fb = document.querySelector('[data-bega-frame]'); if (fb) document._fb = fb; }   // página de Bega con un marco: el JS ve el marco como su página
  dirty = false;
  const scripts = [];
  for (const s of walk(document)) if (s.localName === 'script') {
    s._started = true;
    const t = (s.getAttribute('type') || '').toLowerCase();
    if (t === 'importmap') { addImportMap(s.textContent); continue; }
    if (t && !/javascript|ecmascript|^module$|^text\/babel$/.test(t)) continue;
    if (s.hasAttribute('nomodule')) continue;
    scripts.push({ el: s, src: s.getAttribute('src') ? absURL(s.getAttribute('src')) : '', module: t === 'module', defer: s.hasAttribute('defer') || s.hasAttribute('async') || t === 'module' });
  }
  G.__bega_scripts = scripts;
  return JSON.stringify(scripts.map(s => ({ src: s.src, defer: s.defer })));
};
G.__bega_run = function (i, code) {
  const s = G.__bega_scripts[i]; if (!s) return;
  if (s.module) { modRun(s.src || B.url.replace(/#.*$/, '') + '#bega-mod-' + (++modInline), String(code)).catch(report); return; }
  curScript = s.el;
  try { B.run(code, s.src || B.url.replace(/[?#].*$/, '') + ' (script en línea ' + i + ')'); } catch (e) { report(e); }
  curScript = null;
};
G.__bega_inline = function (i) { const s = G.__bega_scripts[i]; return s ? s.el.textContent : ''; };
G.__bega_ready = function () {
  document.readyState = 'interactive';
  document.dispatchEvent(new Event_('DOMContentLoaded', { bubbles: true }));
  document.readyState = 'complete';
  document.dispatchEvent(new Event_('readystatechange'));
  G.dispatchEvent(new Event_('load'));
  if (typeof G.onload === 'function') try { G.onload(new Event_('load')); } catch (e) { report(e); }
};
G.__bega_tick = function (now) {
  let n = 0; if (medias.size) mediaTick();
  const t0_ = B.now();
  for (const t of timers.slice()) {
    if (t.at > now || n > 200) continue;
    if (n > 0 && B.now() - t0_ > 6) break;                   // como mucho ~12 ms por fotograma: el resto, en el siguiente
    if (!timers.includes(t)) continue;
    if (t.rep) t.at = now + t.rep; else clearTimer(t.id);
    n++; try { t.f.apply(G, t.args || []); } catch (e) { report(e); }
  }
  return timers.length;
};
G.__bega_next = function () { let m = 1e15; for (const t of timers) if (t.at < m) m = t.at; return m; };
G.__bega_dirty = function () { const d = dirty; dirty = false; return d; };
G.__bega_html = function () { nidMap = new Map(); try { return ser(document); } catch (e) { try { console.error('No se pudo pasar la página a HTML: ' + e + (e && e.stack ? '\n' + e.stack : '')); } catch (e2) {} return undefined; } };
G.__bega_boxes = function (ab, sy) {
  const f = new Float32Array(ab); const m = new Map();
  for (let i = 0; i + 4 < f.length; i += 5) m.set(f[i], [f[i + 1], f[i + 2], f[i + 3], f[i + 4]]);
  boxes = m; boxScroll = sy || 0; G.scrollY = G.pageYOffset = boxScroll;
  const fb = document._fb, b = fb && fb._nid && m.get(fb._nid);           // en un marco, la «ventana» es el marco
  if (b && b[2] > 0 && (Math.round(b[2]) !== G.innerWidth || Math.round(b[3]) !== G.innerHeight)) {
    G.innerWidth = G.outerWidth = B.vw = Math.round(b[2]); G.innerHeight = B.vh = Math.round(b[3]); G.outerHeight = G.innerHeight + 80;
    addTimer(() => G.dispatchEvent(new Event_('resize')), 1, [], false);
  }
};
// Ratón de verdad: el evento va al elemento más profundo bajo el puntero y sube por sus padres (como en Chrome)
let hoverEl = null;
function mev(type, el, x, y, extra) {
  const E = type.startsWith('pointer') && G.PointerEvent ? G.PointerEvent : MouseEvent_;
  const ev = new E(type, Object.assign({ bubbles: !(type === 'mouseenter' || type === 'mouseleave' || type === 'pointerenter' || type === 'pointerleave'), cancelable: true, clientX: x, clientY: y }, extra || {}));
  ev.isTrusted = true; ev.pageX = x; ev.pageY = y + boxScroll; ev.screenX = x; ev.screenY = y; ev.offsetX = x; ev.offsetY = y; ev.buttons = extra && extra.buttons || 0; ev.view = G; ev.relatedTarget = extra && extra.relatedTarget || null;
  if (type.startsWith('pointer')) { ev.pointerId = 1; ev.pointerType = 'mouse'; ev.isPrimary = true; }
  el.dispatchEvent(ev); return ev;
}
function hoverTo(el, x, y) {
  if (el === hoverEl) return;
  const old = hoverEl; hoverEl = el;
  const chain = n => { const a = []; for (; n && n.nodeType === 1; n = n.parentNode) a.push(n); return a; };
  const oa = chain(old), na = chain(el);
  if (old) { mev('pointerout', old, x, y, { relatedTarget: el }); mev('mouseout', old, x, y, { relatedTarget: el }); for (const n of oa) if (!na.includes(n)) { mev('pointerleave', n, x, y); mev('mouseleave', n, x, y); } }
  if (el) { mev('pointerover', el, x, y, { relatedTarget: old }); mev('mouseover', el, x, y, { relatedTarget: old }); for (const n of na.slice().reverse()) if (!oa.includes(n)) { mev('pointerenter', n, x, y); mev('mouseenter', n, x, y); } }
}
G.__bega_pointer = function (kind, nid, x, y, cid) {
  if (kind === 'leave') { hoverTo(null, x, y); return 0; }
  let el = nidMap.get(nid) || (cid ? clickMap.get(cid) : null); if (!el) return 0;
  if (kind === 'move') { hoverTo(el, x, y); mev('pointermove', el, x, y); mev('mousemove', el, x, y); return 0; }
  hoverTo(el, x, y);
  const pd = mev('pointerdown', el, x, y, { buttons: 1 }); const md = pd.defaultPrevented ? pd : mev('mousedown', el, x, y, { buttons: 1 });
  if (!md.defaultPrevented && el.focus) { let f = el; while (f && f.nodeType === 1 && !/^(a|button|input|select|textarea)$/.test(f.localName) && !f.hasAttribute('tabindex')) f = f.parentNode; if (f && f.nodeType === 1) setFocus(f); }
  mev('pointerup', el, x, y); mev('mouseup', el, x, y);
  { const b = el.closest && el.closest('button,input[type=submit],input[type=button],[role=button]'); if (b && !b.closest('form')) begaCred(null); }   // entradas por JavaScript sin formulario
  const ck = mev('click', el, x, y, { detail: 1 });
  if (ck.defaultPrevented) return 1;
  defaultAction(el); return 2;
};
// Pantalla completa: el elemento ocupa toda la ventana y Bega maximiza la ventana
function fsEv(el) {                       // fullscreenchange: en el elemento y sube hasta document (una vez)
  const t = el && el.parentNode ? el : document;
  t.dispatchEvent(new Event_('fullscreenchange', { bubbles: true })); t.dispatchEvent(new Event_('webkitfullscreenchange', { bubbles: true }));
}
function enterFs(el) {
  if (fsEl === el) return Promise.resolve();
  fsEl = el; document.fullscreenElement = document.webkitFullscreenElement = document.webkitCurrentFullScreenElement = el; touch(); B.notify('\u0001fs:1');
  addTimer(() => fsEv(el), 1, [], false); return Promise.resolve();
}
function exitFs() {
  const el = fsEl; if (!el) return Promise.resolve();
  fsEl = null; document.fullscreenElement = document.webkitFullscreenElement = document.webkitCurrentFullScreenElement = null; touch(); B.notify('\u0001fs:0');
  addTimer(() => fsEv(el), 1, [], false);
  return Promise.resolve();
}
G.__bega_exit_fs = function () { exitFs(); };
// Teclado en un campo: keydown, el texto nuevo (value + input) y keyup, como en Chrome. Intro: envío implícito del formulario
const KCODE = { Enter: 13, Backspace: 8, Escape: 27, Tab: 9 };
G.__bega_key = function (nid, key, val) {
  const el = nidMap.get(nid); if (!el) return 0;
  if (document.activeElement !== el) setFocus(el);
  const kc = KCODE[key] || (key.length === 1 ? key.toUpperCase().charCodeAt(0) : 0);
  const kev = t => new KeyboardEvent_(t, { key, code: key.length === 1 ? (/[a-z]/i.test(key) ? 'Key' + key.toUpperCase() : /\d/.test(key) ? 'Digit' + key : '') : key, keyCode: kc, bubbles: true, cancelable: true });
  const kd = kev('keydown'); kd.which = kc; kd.charCode = 0;
  if (!el.dispatchEvent(kd)) { el.dispatchEvent(kev('keyup')); return 1; }
  if (key.length === 1) { const kp = kev('keypress'); kp.which = kp.charCode = kc; if (!el.dispatchEvent(kp)) { el.dispatchEvent(kev('keyup')); return 1; } }
  if (val !== null && val !== undefined && String(val) !== el.value) {
    el.value = val;
    const ie = new Event_('input', { bubbles: true }); ie.inputType = key === 'Backspace' ? 'deleteContentBackward' : 'insertText'; ie.data = key.length === 1 ? key : null; el.dispatchEvent(ie);
  }
  el.dispatchEvent(kev('keyup'));
  if (key === 'Enter' && el.localName === 'input') {
    el.dispatchEvent(new Event_('change', { bubbles: true }));
    const f = el.form || el.closest('form'); if (!f) { begaCred(null); return 2; }
    const sb = f.querySelector('button:not([type]),button[type=submit],input[type=submit],input[type=image]');
    if (sb) { if (!sb.hasAttribute('disabled')) sb.click(); } else formSubmit(f, true, null);
    return 2;
  }
  return 0;
};
G.__bega_click = function (id) {
  const el = clickMap.get(+id); if (!el) return;
  const ev = new MouseEvent_('click', { bubbles: true, cancelable: true });
  if (el.dispatchEvent(ev)) defaultAction(el);
};
G.__bega_net = function (id, status, body, headers, url, bytes) {
  const p = pending.get(id); if (!p) return; pending.delete(id);
  if (status <= 0) p.rej(new TypeError('Failed to fetch')); else { let h = {}; try { h = JSON.parse(headers || '{}'); } catch (e) {} p.res({ status, body, headers: h, url, bytes }); }
};
G.__bega_title = function () { return document.title; };
})(globalThis);
