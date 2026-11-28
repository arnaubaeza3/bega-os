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
  rsquo:'’', lsquo:'‘', rdquo:'”', ldquo:'“', trade:'™', deg:'°', shy:'' };
function decode(s) {
  if (s.indexOf('&') < 0) return s;
  return s.replace(/&(#x[0-9a-fA-F]+|#[0-9]+|[a-zA-Z]+);?/g, (m, e) => {
    if (e[0] === '#') { const c = e[1] === 'x' || e[1] === 'X' ? parseInt(e.slice(2), 16) : parseInt(e.slice(1), 10); try { return String.fromCodePoint(c); } catch (_) { return m; } }
    return ENT[e] !== undefined ? ENT[e] : m;
  });
}
const escT = s => s.replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');
const escA = s => String(s).replace(/&/g, '&amp;').replace(/"/g, '&quot;');
let dirty = false, version = 0;
function touch() { dirty = true; version++; }
let clickId = 1; const clickMap = new Map();

// ---------------- Eventos ----------------
class Event_ {
  constructor(type, o) { o = o || {}; this.type = type; this.bubbles = !!o.bubbles; this.cancelable = !!o.cancelable; this.detail = o.detail;
    this.defaultPrevented = false; this._stop = false; this.target = null; this.currentTarget = null; this.timeStamp = B.now(); this.isTrusted = false; }
  preventDefault() { this.defaultPrevented = true; }
  stopPropagation() { this._stop = true; }
  stopImmediatePropagation() { this._stop = true; this._stopNow = true; }
  composedPath() { const p = []; for (let n = this.target; n; n = n.parentNode) p.push(n); p.push(G); return p; }
}
class EventTarget_ {
  addEventListener(t, f, o) {
    if (!f) return; if (!this._ls) this._ls = Object.create(null);
    const l = this._ls[t] || (this._ls[t] = []);
    if (l.some(x => x.f === f)) return;
    l.push({ f, once: !!(o && typeof o === 'object' && o.once) });
    if (this.nodeType === 1 && (t === 'click' || t === 'mousedown' || t === 'pointerdown' || t === 'touchstart' || t === 'mouseup' || t === 'pointerup')) this._clickable();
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
    const path = []; for (let n = this; n; n = n.parentNode) path.push(n);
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
  get isConnected() { let n = this; while (n.parentNode) n = n.parentNode; return n === document; }
  hasChildNodes() { return this.childNodes.length > 0; }
  contains(o) { for (let n = o; n; n = n.parentNode) if (n === this) return true; return false; }
  getRootNode() { let n = this; while (n.parentNode) n = n.parentNode; return n; }
  _adopt(n) {
    if (n.nodeType === 11) { const k = n.childNodes.slice(); n.childNodes = []; k.forEach(c => c.parentNode = null); return k; }
    if (n.parentNode) n.parentNode.removeChild(n);
    return [n];
  }
  appendChild(n) { for (const c of this._adopt(n)) { c.parentNode = this; this.childNodes.push(c); } touch(); return n; }
  insertBefore(n, ref) {
    if (!ref) return this.appendChild(n);
    const list = this._adopt(n); let i = this.childNodes.indexOf(ref); if (i < 0) i = this.childNodes.length;
    for (const c of list) { c.parentNode = this; this.childNodes.splice(i++, 0, c); }
    touch(); return n;
  }
  removeChild(n) { const i = this.childNodes.indexOf(n); if (i >= 0) { this.childNodes.splice(i, 1); n.parentNode = null; touch(); } return n; }
  replaceChild(n, old) { this.insertBefore(n, old); return this.removeChild(old); }
  remove() { if (this.parentNode) this.parentNode.removeChild(this); }
  _nodes(args) { return args.map(a => typeof a === 'object' && a && a.nodeType ? a : document.createTextNode(String(a))); }
  append(...a) { for (const n of this._nodes(a)) this.appendChild(n); }
  prepend(...a) { const f = this.firstChild; for (const n of this._nodes(a)) this.insertBefore(n, f); }
  before(...a) { const p = this.parentNode; if (p) for (const n of this._nodes(a)) p.insertBefore(n, this); }
  after(...a) { const p = this.parentNode; if (!p) return; let r = this.nextSibling; for (const n of this._nodes(a)) p.insertBefore(n, r); }
  replaceWith(...a) { const p = this.parentNode; if (!p) return; this.before(...a); this.remove(); }
  replaceChildren(...a) { for (const c of this.childNodes) c.parentNode = null; this.childNodes = []; this.append(...a); }
  get textContent() { if (this.nodeType === 3 || this.nodeType === 8) return this.data; let s = ''; for (const c of this.childNodes) if (c.nodeType !== 8) s += c.textContent; return s; }
  set textContent(v) { if (this.nodeType === 3 || this.nodeType === 8) { this.data = String(v); touch(); return; } for (const c of this.childNodes) c.parentNode = null; this.childNodes = []; if (v !== '' && v != null) this.appendChild(new Text_(String(v))); touch(); }
  get nodeValue() { return this.nodeType === 3 || this.nodeType === 8 ? this.data : null; }
  set nodeValue(v) { if (this.nodeType === 3 || this.nodeType === 8) { this.data = String(v); touch(); } }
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
class Text_ extends Node_ { constructor(d) { super(3, '#text'); this.data = d; } get length() { return this.data.length; } get wholeText() { return this.data; } splitText(i) { const t = new Text_(this.data.slice(i)); this.data = this.data.slice(0, i); this.after(t); return t; } }
class Comment_ extends Node_ { constructor(d) { super(8, '#comment'); this.data = d; } }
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
    get(t, k) { if (k in t) return t[k]; if (typeof k !== 'string') return undefined; return parse()[kebab(k)] || ''; },
    set(t, k, v) { if (k === 'cssText') { t.cssText = v; return true; } const o = parse(); o[kebab(String(k))] = v == null ? '' : String(v); write(o); return true; },
  });
}
const REFLECT = ['id', 'title', 'lang', 'dir', 'name', 'type', 'alt', 'src', 'href', 'rel', 'target', 'action', 'method', 'placeholder', 'role', 'for', 'content', 'charset', 'width', 'height', 'colspan', 'rowspan', 'min', 'max', 'step', 'pattern', 'accept', 'autocomplete', 'tabIndex'];
class Element_ extends Node_ {
  constructor(name) { const n = String(name).toLowerCase(); super(1, n.toUpperCase()); this.localName = n; this._attrs = []; this._style = null; }
  get tagName() { return this.nodeName; }
  get namespaceURI() { return 'http://www.w3.org/1999/xhtml'; }
  getAttribute(n) { n = String(n).toLowerCase(); const a = this._attrs.find(x => x[0] === n); return a ? a[1] : null; }
  setAttribute(n, v) { n = String(n).toLowerCase(); v = String(v); const a = this._attrs.find(x => x[0] === n); if (a) a[1] = v; else this._attrs.push([n, v]); if (n.startsWith('on')) this._clickable(); touch(); }
  removeAttribute(n) { n = String(n).toLowerCase(); const i = this._attrs.findIndex(x => x[0] === n); if (i >= 0) { this._attrs.splice(i, 1); touch(); } }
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
    return new Proxy({}, { get(t, k) { return typeof k === 'string' ? el.getAttribute('data-' + kebab(k)) ?? undefined : undefined; },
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
  set innerHTML(v) { for (const c of this.childNodes) c.parentNode = null; this.childNodes = []; parseInto(this, String(v == null ? '' : v)); touch(); }
  get outerHTML() { return ser(this); }
  set outerHTML(v) { const f = document.createDocumentFragment(); parseInto(f, String(v)); this.replaceWith(f); }
  get innerText() { return this.textContent; } set innerText(v) { this.textContent = v; }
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
  getBoundingClientRect() { return { x: 0, y: 0, top: 0, left: 0, right: 800, bottom: 20, width: 800, height: 20 }; }
  getClientRects() { return [this.getBoundingClientRect()]; }
  get offsetWidth() { return 800; } get offsetHeight() { return 20; } get clientWidth() { return 800; } get clientHeight() { return 20; }
  get offsetTop() { return 0; } get offsetLeft() { return 0; } get offsetParent() { return this.parentElement; }
  get scrollWidth() { return 800; } get scrollHeight() { return 20; } scrollTop = 0; scrollLeft = 0;
  scrollIntoView() {} scrollTo() {} scroll() {} focus() { document.activeElement = this; } blur() {}
  click() { const ev = new MouseEvent_('click', { bubbles: true, cancelable: true }); const ok = this.dispatchEvent(ev); if (ok) defaultAction(this); }
  animate() { return { finished: Promise.resolve(), cancel() {}, play() {}, pause() {}, onfinish: null }; }
  attachShadow() { const f = document.createElement('div'); this.appendChild(f); return f; }
  get hidden() { return this.hasAttribute('hidden'); } set hidden(v) { this.toggleAttribute('hidden', !!v); }
  get value() { if (this.localName === 'textarea') return this._value ?? this.textContent; if (this.localName === 'select') { const o = this.querySelector('option[selected]') || this.querySelector('option'); return o ? (o.getAttribute('value') ?? o.textContent) : ''; } return this._value ?? (this.getAttribute('value') || ''); }
  set value(v) { this._value = String(v); if (this.localName === 'input') this.setAttribute('value', v); touch(); }
  get checked() { return this.hasAttribute('checked'); } set checked(v) { this.toggleAttribute('checked', !!v); }
  get disabled() { return this.hasAttribute('disabled'); } set disabled(v) { this.toggleAttribute('disabled', !!v); }
  get selected() { return this.hasAttribute('selected'); } set selected(v) { this.toggleAttribute('selected', !!v); }
  get options() { return this.querySelectorAll('option'); }
  get selectedIndex() { return Math.max(0, this.querySelectorAll('option').findIndex(o => o.selected)); }
  get form() { return this.closest('form'); }
  get elements() { return this.querySelectorAll('input,select,textarea,button'); }
  submit() { defaultAction(this); } reset() {}
  get text() { return this.textContent; } set text(v) { this.textContent = v; }
  get content() { if (this.localName !== 'template') return this.getAttribute('content'); const f = document.createDocumentFragment(); for (const c of this.childNodes) f.appendChild(c.cloneNode(true)); return f; }
  get complete() { return true; } get naturalWidth() { return +this.getAttribute('width') || 0; } get naturalHeight() { return +this.getAttribute('height') || 0; }
  get sheet() { return null; }
  _clickable() { if (!this._cid) { this._cid = clickId++; clickMap.set(this._cid, this); touch(); } }
}
for (const p of REFLECT) {
  const a = p === 'tabIndex' ? 'tabindex' : p === 'for' ? 'for' : p;
  if (!Object.getOwnPropertyDescriptor(Element_.prototype, p)) Object.defineProperty(Element_.prototype, p, { get() { const v = this.getAttribute(a); if (p === 'href' || p === 'src' || p === 'action') return v == null ? '' : absURL(v); return v == null ? '' : v; }, set(v) { this.setAttribute(a, v); }, configurable: true });
}
Object.defineProperty(Element_.prototype, 'htmlFor', { get() { return this.getAttribute('for') || ''; }, set(v) { this.setAttribute('for', v); } });
for (const ev of ['click', 'load', 'error', 'change', 'input', 'submit', 'keydown', 'keyup', 'mouseover', 'mouseout', 'focus', 'blur', 'scroll', 'resize', 'mousedown', 'mouseup', 'touchstart']) {
  const d = { get() { return this['_on' + ev] || null; }, set(f) { this['_on' + ev] = f; if (ev === 'click' || ev === 'mousedown' || ev === 'touchstart') this._clickable && this._clickable(); }, configurable: true };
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
function parseInto(root, html, doc) {
  const stack = [root];
  const top = () => stack[stack.length - 1];
  const add = n => { n.parentNode = top(); top().childNodes.push(n); };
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
function ser(n) {
  if (n.nodeType === 3) { const p = n.parentNode; return p && p.nodeType === 1 && (p.localName === 'script' || p.localName === 'style') ? n.data : escT(n.data); }
  if (n.nodeType === 8) return '<!--' + n.data + '-->';
  if (n.nodeType === 11 || n.nodeType === 9) return n.childNodes.map(ser).join('');
  let s = '<' + n.localName;
  for (const a of n._attrs) s += ' ' + a[0] + '="' + escA(a[1]) + '"';
  if (n._cid) s += ' data-bega-click="' + n._cid + '"';
  if (n.localName === 'input' && n._value !== undefined && !n.hasAttribute('value')) s += ' value="' + escA(n._value) + '"';
  s += '>';
  if (VOID.has(n.localName)) return s;
  for (const c of n.childNodes) s += ser(c);
  return s + '</' + n.localName + '>';
}

// ---------------- document ----------------
class Document_ extends Node_ {
  constructor() { super(9, '#document'); this.readyState = 'loading'; this.activeElement = null; this._cookie = ''; this.visibilityState = 'visible'; this.hidden = false; this.characterSet = 'UTF-8'; this.compatMode = 'CSS1Compat'; this.referrer = ''; }
  get documentElement() { return this.childNodes.find(c => c.nodeType === 1) || null; }
  get head() { return this._find('head'); } get body() { return this._find('body'); }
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
  createElement(t) { return new Element_(t); } createElementNS(ns, t) { return new Element_(t); }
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
  elementFromPoint() { return this.body; }
}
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
URL_.createObjectURL = () => 'blob:bega'; URL_.revokeObjectURL = () => {};
URL_.canParse = (u, b) => { try { new URL_(u, b); return true; } catch (e) { return false; } };
class URLSearchParams_ {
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
  let hs = ''; if (headers) for (const k of Object.keys(headers)) { const kl = k.toLowerCase(); if (kl === 'host' || kl === 'content-length' || kl === 'cookie' || kl === 'connection') continue; hs += k + ': ' + String(headers[k]).replace(/[\r\n]/g, ' ') + '\r\n'; }
  if (body != null && typeof body === 'object' && !(headers && Object.keys(headers).some(k => k.toLowerCase() === 'content-type'))) { if (body instanceof URLSearchParams_) { hs += 'Content-Type: application/x-www-form-urlencoded\r\n'; } }
  if (body != null && typeof body === 'string' && method && method !== 'GET' && !/content-type:/i.test(hs)) hs += 'Content-Type: text/plain;charset=UTF-8\r\n';
  return new Promise((res, rej) => { const id = reqId++; pending.set(id, { res, rej }); B.fetch(id, absURL(url), method || 'GET', body == null ? '' : String(body), hs); });
}
class Headers_ { constructor(h) { this._m = new Map(); if (h) { if (h instanceof Headers_) h.forEach((v, k) => this.set(k, v)); else if (Array.isArray(h)) h.forEach(([k, v]) => this.set(k, v)); else for (const k of Object.keys(h)) this.set(k, h[k]); } }
  get(k) { return this._m.get(String(k).toLowerCase()) ?? null; } set(k, v) { this._m.set(String(k).toLowerCase(), String(v)); } append(k, v) { this.set(k, v); } has(k) { return this._m.has(String(k).toLowerCase()); } delete(k) { this._m.delete(String(k).toLowerCase()); }
  forEach(f) { this._m.forEach((v, k) => f(v, k, this)); } entries() { return this._m.entries(); } [Symbol.iterator]() { return this._m.entries(); } }
class Response_ {
  constructor(body, o) { o = o || {}; this._b = body == null ? '' : String(body); this.status = o.status ?? 200; this.statusText = o.statusText || ''; this.ok = this.status >= 200 && this.status < 300; this.headers = new Headers_(o.headers); this.url = o.url || ''; this.redirected = false; this.type = 'basic'; this.bodyUsed = false; }
  text() { this.bodyUsed = true; return Promise.resolve(this._b); }
  json() { this.bodyUsed = true; return new Promise((r, j) => { try { r(JSON.parse(this._b)); } catch (e) { j(e); } }); }
  arrayBuffer() { const a = new Uint8Array(this._b.length); for (let i = 0; i < a.length; i++) a[i] = this._b.charCodeAt(i) & 255; return Promise.resolve(a.buffer); }
  blob() { return this.text(); } clone() { return new Response_(this._b, this); }
}
function fetch_(input, init) {
  init = init || {}; const url = typeof input === 'string' ? input : input && input.url ? input.url : String(input);
  const h = init.headers instanceof Headers_ ? Object.fromEntries(init.headers._m) : init.headers;
  return netRequest(url, (init.method || 'GET').toUpperCase(), init.body, h).then(r => new Response_(r.body, { status: r.status, headers: r.headers, url: r.url }));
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
      this.response = this.responseType === 'json' ? (() => { try { return JSON.parse(r.body); } catch (e) { return null; } })() : r.body;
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
const Observer = class { constructor(cb) { this._cb = cb; } observe() {} unobserve() {} disconnect() {} takeRecords() { return []; } };
class IntersectionObserver_ { constructor(cb) { this._cb = cb; } observe(el) { const cb = this._cb; addTimer(() => { try { cb([{ target: el, isIntersecting: true, intersectionRatio: 1, boundingClientRect: {}, intersectionRect: {}, rootBounds: null, time: B.now() }], this); } catch (e) { report(e); } }, 0); } unobserve() {} disconnect() {} takeRecords() { return []; } }

const W = G;
const props = {
  window: G, self: G, top: G, parent: G, frames: G, globalThis: G, document,
  navigator: { userAgent: 'Mozilla/5.0 (Bega OS; BegaWeb) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0 Safari/537.36', language: 'es-ES', languages: ['es-ES', 'es'], platform: 'Bega', vendor: 'Bega', cookieEnabled: true, onLine: true, hardwareConcurrency: 4, maxTouchPoints: 0, doNotTrack: '1',
    sendBeacon: () => true, clipboard: { writeText: () => Promise.resolve(), readText: () => Promise.resolve('') }, serviceWorker: undefined, mediaDevices: undefined, userAgentData: { brands: [], mobile: false, platform: 'Bega' }, permissions: { query: () => Promise.resolve({ state: 'denied' }) } },
  location: loc, history: { length: 1, state: null, pushState(s, t, u) { this.state = s; if (u) B.url = absURL(u); }, replaceState(s, t, u) { this.state = s; if (u) B.url = absURL(u); }, back() {}, forward() {}, go() {} },
  screen: { width: 1920, height: 1080, availWidth: 1920, availHeight: 1080, colorDepth: 24, pixelDepth: 24, orientation: { type: 'landscape-primary', angle: 0 } },
  innerWidth: 1280, innerHeight: 800, outerWidth: 1280, outerHeight: 800, devicePixelRatio: 1, scrollX: 0, scrollY: 0, pageXOffset: 0, pageYOffset: 0,
  localStorage: pstore(), sessionStorage: store(),
  setTimeout: (f, ms, ...a) => addTimer(f, ms, a, false), setInterval: (f, ms, ...a) => addTimer(f, ms, a, true),
  clearTimeout: clearTimer, clearInterval: clearTimer,
  requestAnimationFrame: f => addTimer(() => f(B.now()), 16, [], false), cancelAnimationFrame: clearTimer,
  requestIdleCallback: f => addTimer(() => f({ didTimeout: false, timeRemaining: () => 10 }), 1, [], false), cancelIdleCallback: clearTimer,
  queueMicrotask: f => Promise.resolve().then(f),
  alert: m => B.notify(String(m)), confirm: m => { B.notify(String(m)); return true; }, prompt: () => null, print() {}, open: u => { if (u) B.nav(absURL(u)); return null; }, close() {}, focus() {}, blur() {}, stop() {},
  scrollTo() {}, scrollBy() {}, scroll() {}, moveTo() {}, resizeTo() {},
  getComputedStyle: el => new Proxy({}, { get(t, k) { if (k === 'getPropertyValue') return p => el && el.style ? el.style.getPropertyValue(p) : ''; if (k === 'display') return el && el.hidden ? 'none' : 'block'; if (k === 'visibility') return 'visible'; return el && el.style ? el.style[k] || '' : ''; } }),
  matchMedia: q => ({ matches: /prefers-color-scheme:\s*light|min-width:\s*([0-9]|[1-9][0-9]|[1-9][0-9][0-9]|1[01][0-9][0-9]|12[0-7][0-9])px/.test(q), media: q, addListener() {}, removeListener() {}, addEventListener() {}, removeEventListener() {}, onchange: null }),
  console: { log: (...a) => B.log(a.map(fmt).join(' ')), info: (...a) => B.log(a.map(fmt).join(' ')), warn: (...a) => B.log('⚠ ' + a.map(fmt).join(' ')), error: (...a) => B.log('✖ ' + a.map(fmt).join(' ')), debug() {}, trace() {}, table: (...a) => B.log(a.map(fmt).join(' ')), group() {}, groupCollapsed() {}, groupEnd() {}, time() {}, timeEnd() {}, assert() {}, dir: (...a) => B.log(a.map(fmt).join(' ')), count() {} },
  performance: { now: () => B.now() - t0, timeOrigin: Date.now(), mark() {}, measure() {}, getEntriesByType: () => [], getEntriesByName: () => [], getEntries: () => [], timing: {} },
  fetch: fetch_, XMLHttpRequest: XHR_, Headers: Headers_, Response: Response_, Request: class { constructor(u, o) { this.url = String(u); Object.assign(this, o || {}); } },
  URL: URL_, URLSearchParams: URLSearchParams_, Event: Event_, CustomEvent: CustomEvent_, MouseEvent: MouseEvent_, KeyboardEvent: KeyboardEvent_, FocusEvent: Event_, InputEvent: Event_, PointerEvent: MouseEvent_, TouchEvent: Event_, UIEvent: Event_, ErrorEvent: Event_, PopStateEvent: Event_, HashChangeEvent: Event_, MessageEvent: Event_, StorageEvent: Event_, AnimationEvent: Event_, TransitionEvent: Event_, PageTransitionEvent: Event_, ProgressEvent: Event_,
  EventTarget: EventTarget_, Node: Node_, Element: Element_, HTMLElement: Element_, SVGElement: Element_, Text: Text_, Comment: Comment_, DocumentFragment: Fragment_, Document: Document_, HTMLDocument: Document_,
  HTMLDivElement: Element_, HTMLSpanElement: Element_, HTMLAnchorElement: Element_, HTMLImageElement: Element_, HTMLInputElement: Element_, HTMLButtonElement: Element_, HTMLFormElement: Element_, HTMLScriptElement: Element_, HTMLIFrameElement: Element_, HTMLTemplateElement: Element_, HTMLCanvasElement: Element_, HTMLVideoElement: Element_, HTMLMediaElement: Element_, HTMLSelectElement: Element_, HTMLTextAreaElement: Element_, HTMLLinkElement: Element_, HTMLStyleElement: Element_, HTMLMetaElement: Element_, HTMLBodyElement: Element_, HTMLHeadElement: Element_, HTMLHtmlElement: Element_, HTMLUListElement: Element_, HTMLLIElement: Element_, HTMLParagraphElement: Element_, HTMLTableElement: Element_, HTMLLabelElement: Element_, HTMLOptionElement: Element_, HTMLHeadingElement: Element_, HTMLUnknownElement: Element_, HTMLSlotElement: Element_,
  NodeList: Array, HTMLCollection: Array, DOMParser: class { parseFromString(s) { const d = new Document_(); parseInto(d, String(s)); return d; } }, XMLSerializer: class { serializeToString(n) { return ser(n); } },
  Image: class extends Element_ { constructor(w, h) { super('img'); if (w) this.setAttribute('width', w); if (h) this.setAttribute('height', h); } },
  Audio: class extends Element_ { constructor() { super('audio'); } play() { return Promise.resolve(); } pause() {} },
  MutationObserver: Observer, ResizeObserver: Observer, PerformanceObserver: Object.assign(Observer, { supportedEntryTypes: [] }), IntersectionObserver: IntersectionObserver_,
  customElements: { define() {}, get() { return undefined; }, whenDefined: () => Promise.resolve() },
  CSS: { supports: () => false, escape: s => String(s).replace(/([^\w-])/g, '\\$1') },
  Blob: class { constructor(p) { this._s = (p || []).join(''); this.size = this._s.length; } text() { return Promise.resolve(this._s); } },
  FormData: class { constructor() { this._l = []; } append(k, v) { this._l.push([k, v]); } get(k) { const e = this._l.find(x => x[0] === k); return e ? e[1] : null; } entries() { return this._l[Symbol.iterator](); } },
  AbortController: class { constructor() { this.signal = { aborted: false, addEventListener() {}, removeEventListener() {} }; } abort() { this.signal.aborted = true; } },
  TextEncoder: class { encode(s) { s = unescape(encodeURIComponent(String(s))); const a = new Uint8Array(s.length); for (let i = 0; i < s.length; i++) a[i] = s.charCodeAt(i); return a; } },
  TextDecoder: class { decode(a) { if (!a) return ''; const u = new Uint8Array(a.buffer || a); let s = ''; for (const b of u) s += String.fromCharCode(b); try { return decodeURIComponent(escape(s)); } catch (e) { return s; } } },
  atob: s => { const c = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/'; s = String(s).replace(/[^A-Za-z0-9+/]/g, ''); let o = '', b = 0, n = 0; for (const ch of s) { b = b << 6 | c.indexOf(ch); n += 6; if (n >= 8) { n -= 8; o += String.fromCharCode(b >> n & 255); } } return o; },
  btoa: s => { const c = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/'; s = String(s); let o = ''; for (let i = 0; i < s.length; i += 3) { const a = s.charCodeAt(i), b = s.charCodeAt(i + 1), d = s.charCodeAt(i + 2); const v = a << 16 | (b || 0) << 8 | (d || 0); o += c[v >> 18 & 63] + c[v >> 12 & 63] + (i + 1 < s.length ? c[v >> 6 & 63] : '=') + (i + 2 < s.length ? c[v & 63] : '='); } return o; },
  crypto: { getRandomValues: a => { for (let i = 0; i < a.length; i++) a[i] = Math.floor(Math.random() * 256); return a; }, randomUUID: () => 'xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx'.replace(/[xy]/g, c => { const r = Math.random() * 16 | 0; return (c === 'x' ? r : r & 3 | 8).toString(16); }) },
  structuredClone: v => JSON.parse(JSON.stringify(v)),
  getSelection: () => ({ toString: () => '', removeAllRanges() {}, addRange() {}, rangeCount: 0 }),
  origin: '', isSecureContext: true, name: '', status: '', closed: false, length: 0, opener: null, frameElement: null, onload: null, onerror: null,
};
const t0 = B.now();
function fmt(v) { if (typeof v === 'string') return v; if (v instanceof Element_) return '<' + v.localName + '>'; try { return JSON.stringify(v); } catch (e) { return String(v); } }
for (const k of Object.keys(props)) { try { Object.defineProperty(G, k, { value: props[k], writable: true, configurable: true }); } catch (e) {} }
G.addEventListener = (t, f, o) => EventTarget_.prototype.addEventListener.call(G, t, f, o);
G.removeEventListener = (t, f) => EventTarget_.prototype.removeEventListener.call(G, t, f);
G.dispatchEvent = function (ev) { ev.target = G; G._fire(ev); return !ev.defaultPrevented; }; G._fire = EventTarget_.prototype._fire;

// ---------------- acciones por defecto (enlaces, formularios) ----------------
function defaultAction(el) {
  for (let n = el; n && n.nodeType === 1; n = n.parentNode) {
    if (n.localName === 'a' && n.getAttribute('href')) { const h = n.getAttribute('href'); if (!h.startsWith('javascript:') && h !== '#') B.nav(absURL(h)); return; }
    if ((n.localName === 'button' && (n.getAttribute('type') || 'submit') === 'submit') || n.localName === 'form') {
      const f = n.localName === 'form' ? n : n.closest('form'); if (!f) return;
      const ev = new Event_('submit', { bubbles: true, cancelable: true }); if (!f.dispatchEvent(ev)) return;
      const q = f.querySelectorAll('input[name],select[name],textarea[name]').filter(i => !['checkbox', 'radio'].includes(i.getAttribute('type')) || i.checked).map(i => encodeURIComponent(i.getAttribute('name')) + '=' + encodeURIComponent(i.value)).join('&');
      const act = absURL(f.getAttribute('action') || B.url.replace(/[?#].*$/, ''));
      B.nav(act + (act.indexOf('?') < 0 ? '?' : '&') + q); return;
    }
  }
}

// ---------------- API para el C ----------------
G.__bega_load = function (html) {
  document = new Document_(); props.document = document; G.document = document; curScript = null; timers = []; clickMap.clear(); clickId = 1;
  parseInto(document, html);
  // asegurar <html><head><body>
  let h = document.documentElement;
  if (!h || h.localName !== 'html') { const nh = new Element_('html'); const kids = document.childNodes.slice(); document.childNodes = []; for (const k of kids) { k.parentNode = null; nh.appendChild(k); } document.appendChild(nh); h = nh; }
  if (!document.head) { const hd = new Element_('head'); h.insertBefore(hd, h.firstChild); }
  if (!document.body) { const bd = new Element_('body'); for (const k of h.childNodes.slice()) if (k !== document.head) bd.appendChild(k); h.appendChild(bd); }
  dirty = false;
  const scripts = [];
  for (const s of walk(document)) if (s.localName === 'script') {
    const t = (s.getAttribute('type') || '').toLowerCase();
    if (t && !/javascript|ecmascript|^module$|^text\/babel$/.test(t)) continue;
    if (s.hasAttribute('nomodule')) continue;
    scripts.push({ el: s, src: s.getAttribute('src') ? absURL(s.getAttribute('src')) : '', module: t === 'module', defer: s.hasAttribute('defer') || s.hasAttribute('async') || t === 'module' });
  }
  G.__bega_scripts = scripts;
  return JSON.stringify(scripts.map(s => ({ src: s.src, defer: s.defer })));
};
G.__bega_run = function (i, code) {
  const s = G.__bega_scripts[i]; if (!s) return;
  curScript = s.el;
  try { (0, eval)(code); } catch (e) { report(e); }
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
  let n = 0;
  for (const t of timers.slice()) {
    if (t.at > now || n > 200) continue;
    if (!timers.includes(t)) continue;
    if (t.rep) t.at = now + t.rep; else clearTimer(t.id);
    n++; try { t.f.apply(G, t.args || []); } catch (e) { report(e); }
  }
  return timers.length;
};
G.__bega_next = function () { let m = 1e15; for (const t of timers) if (t.at < m) m = t.at; return m; };
G.__bega_dirty = function () { const d = dirty; dirty = false; return d; };
G.__bega_html = function () { return ser(document); };
G.__bega_click = function (id) {
  const el = clickMap.get(+id); if (!el) return;
  const ev = new MouseEvent_('click', { bubbles: true, cancelable: true });
  if (el.dispatchEvent(ev)) defaultAction(el);
};
G.__bega_net = function (id, status, body, headers, url) {
  const p = pending.get(id); if (!p) return; pending.delete(id);
  if (status <= 0) p.rej(new TypeError('Failed to fetch')); else { let h = {}; try { h = JSON.parse(headers || '{}'); } catch (e) {} p.res({ status, body, headers: h, url }); }
};
G.__bega_title = function () { return document.title; };
})(globalThis);
