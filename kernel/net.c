// Bega OS — red: driver Intel e1000/e1000e y pila TCP/IP propia. Creado por Arnau.
//
// Capas, de abajo arriba:
//   Driver e1000  -> la tarjeta que emulan VMware, QEMU y muchas máquinas reales.
//                    Anillos de descriptores en memoria: la tarjeta deja ahí
//                    los paquetes recibidos y recoge los que hay que enviar.
//   Ethernet/ARP  -> tramas y "¿quién tiene la IP x? -> yo, con esta MAC".
//   IPv4 + ICMP   -> direcciones y rutas (y responder a ping).
//   UDP           -> DHCP (pedir IP al router) y DNS (nombre -> IP).
//   TCP           -> conexiones fiables: números de secuencia, ACKs,
//                    retransmisión si algo se pierde, ventana de recepción.
// Una tarea del núcleo revisa la tarjeta cada milisegundo y lleva los
// temporizadores. Los programas usan la red solo con un permiso (handle) de
// tipo NET, y todas las llamadas son NO bloqueantes: la interfaz nunca se congela.
// Todo lo que llega de la red se considera hostil: cada longitud se comprueba.
#include "bega.h"

static spinlock_t nlock;
#define LOCK()   u64 _f = arch_irq_save(); spin_lock(&nlock)
#define UNLOCK() spin_unlock(&nlock); arch_irq_restore(_f)

static u16 rd16(const u8 *p) { return (u16)(p[0] << 8 | p[1]); }
static u32 rd32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static void wr16(u8 *p, u16 v) { p[0] = (u8)(v >> 8); p[1] = (u8)v; }
static void wr32(u8 *p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
static u64 now_ms(void) { return arch_time_ns() / 1000000ull; }
void sha256(const void *data, u64 len, u8 out[32]);
// Aleatoriedad para las claves de TLS: se mezcla en un "pozo" con SHA-256 la
// entropía del hardware (si existe), el reloj de alta resolución y la llegada
// de paquetes. Nunca se devuelve el pozo, solo una huella derivada de él.
static u8 pool[32]; static u64 pool_n;
static void pool_mix(u64 extra) {
    u8 b[64]; u64 v[4] = { arch_random(), arch_time_ns(), extra, ++pool_n };
    memcpy(b, pool, 32); memcpy(b + 32, v, 32);
    sha256(b, 64, pool);
}

// ======================= Driver e1000 / e1000e =======================
#define NRX 32
#define NTX 32
struct rxd { u64 addr; u16 len, csum; u8 status, err; u16 special; };
struct txd { u64 addr; u16 len; u8 cso, cmd, status, css; u16 special; };
static volatile u8 *mmio;
static struct rxd *rx; static struct txd *tx;
static u8 *rxbuf[NRX], *txbuf[NTX]; static u64 txphys[NTX];
static u32 rx_cur, tx_cur;
static u8 mac[6]; static int have_nic, link_up;
static char nic_name[32];
#define R(o) (*(volatile u32 *)(mmio + (o)))

static void e1000_found(u32 b, u32 d, u32 f, u16 vendor, u16 device) {
    if (have_nic || vendor != 0x8086) return;
    static const u16 ids[] = { 0x100E, 0x100F, 0x1004, 0x10D3, 0x10F5, 0x153A, 0x15B8 };
    int ok = 0; for (u32 i = 0; i < sizeof ids / 2; i++) if (ids[i] == device) ok = 1;
    if (!ok) return;
    pci_write32(b, d, f, 0x04, pci_read32(b, d, f, 0x04) | 0x6);     // memoria + bus master
    u32 lo = pci_read32(b, d, f, 0x10);
    u64 bar = lo & ~0xFull;
    if (((lo >> 1) & 3) == 2) bar |= (u64)pci_read32(b, d, f, 0x14) << 32;
    if (!bar) return;
    mmio = vmm_map_phys(bar, 0x20000, VMM_WRITE | VMM_DEVICE);
    R(0xD8) = 0xFFFFFFFF;                                 // sin interrupciones: la revisamos nosotros
    R(0x00) |= 1u << 26;                                  // reset
    u64 end = arch_time_ns() + 50000000ull;
    while ((R(0x00) & (1u << 26)) && arch_time_ns() < end) arch_cpu_relax();
    R(0xD8) = 0xFFFFFFFF;
    R(0x00) = (R(0x00) | (1u << 6) | (1u << 5)) & ~(1u << 3);   // enlace arriba, velocidad automática
    u32 ral = R(0x5400), rah = R(0x5404);
    for (int i = 0; i < 4; i++) mac[i] = (u8)(ral >> (8 * i));
    mac[4] = (u8)rah; mac[5] = (u8)(rah >> 8);
    if (!(rah & (1u << 31))) {                            // sin MAC cargada: leer la EEPROM
        for (int w = 0; w < 3; w++) {
            R(0x14) = 1 | ((u32)w << 8);
            u64 e2 = arch_time_ns() + 10000000ull; u32 v;
            while (!((v = R(0x14)) & (1u << 4)) && arch_time_ns() < e2) arch_cpu_relax();
            mac[w * 2] = (u8)(v >> 16); mac[w * 2 + 1] = (u8)(v >> 24);
        }
    }
    for (int i = 0; i < 128; i++) R(0x5200 + 4 * i) = 0;  // tabla multicast vacía
    u64 rp = pmm_alloc(), tp = pmm_alloc();
    rx = phys_to_virt(rp); tx = phys_to_virt(tp);
    memset(rx, 0, PAGE_SIZE); memset(tx, 0, PAGE_SIZE);
    for (int i = 0; i < NRX; i++) {                       // 2 buffers de 2 KiB por página
        u64 pg = i % 2 ? 0 : pmm_alloc();
        static u64 cur; if (pg) cur = pg;
        rx[i].addr = cur + (i % 2) * 2048; rxbuf[i] = phys_to_virt(rx[i].addr);
    }
    for (int i = 0; i < NTX; i++) {
        u64 pg = i % 2 ? 0 : pmm_alloc();
        static u64 cur; if (pg) cur = pg;
        txphys[i] = cur + (i % 2) * 2048; txbuf[i] = phys_to_virt(txphys[i]);
        tx[i].status = 1;                                 // libre
    }
    R(0x2800) = (u32)rp; R(0x2804) = (u32)(rp >> 32); R(0x2808) = NRX * 16;
    R(0x2810) = 0; R(0x2818) = NRX - 1;
    R(0x100) = (1u << 1) | (1u << 15) | (1u << 26);       // RX: activo, broadcast, quitar CRC, 2 KiB
    R(0x3800) = (u32)tp; R(0x3804) = (u32)(tp >> 32); R(0x3808) = NTX * 16;
    R(0x3810) = 0; R(0x3818) = 0;
    R(0x410) = 0x0060200A;
    R(0x400) = (1u << 1) | (1u << 3) | (0x10u << 4) | (0x40u << 12);   // TX: activo, rellenar cortos
    have_nic = 1;
    const char *n = device == 0x10D3 ? "Intel e1000e" : "Intel e1000";
    int k = 0; while (n[k]) { nic_name[k] = n[k]; k++; } nic_name[k] = 0;
}

static void nic_send(const u8 *frame, u32 len) {
    if (!have_nic || len > 1514) return;
    struct txd *t = &tx[tx_cur];
    if (!(t->status & 1)) return;                         // anillo lleno: se pierde (TCP reenviará)
    memcpy(txbuf[tx_cur], frame, len);
    if (len < 60) { memset(txbuf[tx_cur] + len, 0, 60 - len); len = 60; }
    t->addr = txphys[tx_cur]; t->len = (u16)len; t->cmd = 1 | 2 | 8; t->status = 0;
    tx_cur = (tx_cur + 1) % NTX;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    R(0x3818) = tx_cur;
}

// ======================= Estado de la red =======================
static u32 my_ip, my_mask, my_gw, my_dns;                 // en orden de red "natural" (a.b.c.d = a<<24...)
static u8 frame[1514];
static void eth_send(const u8 *dst, u16 type, u32 plen) {   // la carga ya está en frame + 14
    memcpy(frame, dst, 6); memcpy(frame + 6, mac, 6); wr16(frame + 12, type);
    nic_send(frame, 14 + plen);
}
static const u8 bcast[6] = { 255, 255, 255, 255, 255, 255 };

// ---- ARP ----
#define NARP 16
static struct { u32 ip; u8 mac[6]; u64 t; } arp[NARP];
static u8 *arp_lookup(u32 ip) { for (int i = 0; i < NARP; i++) if (arp[i].ip == ip) return arp[i].mac; return 0; }
static void arp_store(u32 ip, const u8 *m) {
    int slot = 0; u64 old = ~0ull;
    for (int i = 0; i < NARP; i++) { if (arp[i].ip == ip) { slot = i; break; } if (arp[i].t < old) { old = arp[i].t; slot = i; } }
    arp[slot].ip = ip; memcpy(arp[slot].mac, m, 6); arp[slot].t = now_ms();
}
static void arp_send(u16 op, const u8 *tmac, u32 tip) {
    u8 *a = frame + 14;
    wr16(a, 1); wr16(a + 2, 0x0800); a[4] = 6; a[5] = 4; wr16(a + 6, op);
    memcpy(a + 8, mac, 6); wr32(a + 14, my_ip);
    memcpy(a + 18, op == 1 ? (const u8 *)"\0\0\0\0\0\0" : tmac, 6); wr32(a + 24, tip);
    eth_send(op == 1 ? bcast : tmac, 0x0806, 28);
}
static void arp_input(const u8 *a, u32 len) {
    if (len < 28 || rd16(a) != 1 || rd16(a + 2) != 0x0800) return;
    u32 sip = rd32(a + 14), tip = rd32(a + 24);
    if (sip) arp_store(sip, a + 8);
    if (rd16(a + 6) == 1 && my_ip && tip == my_ip) arp_send(2, a + 8, sip);   // nos preguntan a nosotros
}

// ---- IPv4 ----
static u16 csum(const u8 *p, u32 n, u32 sum) {
    for (u32 i = 0; i + 1 < n; i += 2) sum += rd16(p + i);
    if (n & 1) sum += (u32)p[n - 1] << 8;
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return (u16)~sum;
}
static u16 ip_id;
static u32 next_hop(u32 dst) { return (dst & my_mask) == (my_ip & my_mask) ? dst : my_gw; }
// Enviar un paquete IP cuya carga está en frame+34 (plen bytes). 0 si falta la MAC (ARP en curso)
static int ip_send(u32 dst, u8 proto, u32 plen) {
    const u8 *dmac;
    if (dst == 0xFFFFFFFF) dmac = bcast;
    else {
        u32 hop = next_hop(dst);
        dmac = arp_lookup(hop);
        if (!dmac) { u8 save[1500]; memcpy(save, frame + 34, plen); arp_send(1, 0, hop); memcpy(frame + 34, save, plen); return 0; }
    }
    u8 *ip = frame + 14;
    ip[0] = 0x45; ip[1] = 0; wr16(ip + 2, (u16)(20 + plen)); wr16(ip + 4, ip_id++); wr16(ip + 6, 0x4000);
    ip[8] = 64; ip[9] = proto; wr16(ip + 10, 0); wr32(ip + 12, my_ip); wr32(ip + 16, dst);
    wr16(ip + 10, csum(ip, 20, 0));
    eth_send(dmac, 0x0800, 20 + plen);
    return 1;
}
static u16 l4sum(u32 src, u32 dst, u8 proto, const u8 *p, u32 n) {   // pseudo-cabecera TCP/UDP
    u32 s = (src >> 16) + (src & 0xFFFF) + (dst >> 16) + (dst & 0xFFFF) + proto + n;
    return csum(p, n, s);
}

// ---- UDP ----
static int udp_send(u32 dst, u16 sport, u16 dport, const u8 *data, u32 n) {
    u8 *u = frame + 34;
    if (n > 1400) return 0;
    wr16(u, sport); wr16(u + 2, dport); wr16(u + 4, (u16)(8 + n)); wr16(u + 6, 0);
    memcpy(u + 8, data, n);
    u16 c = l4sum(my_ip, dst, 17, u, 8 + n); wr16(u + 6, c ? c : 0xFFFF);
    return ip_send(dst, 17, 8 + n);
}

// ---- DHCP: pedir una IP ----
static u32 dhcp_xid, dhcp_offer, dhcp_server; static int dhcp_state; static u64 dhcp_t;
static void dhcp_send(int type) {
    u8 m[300]; memset(m, 0, sizeof m);
    m[0] = 1; m[1] = 1; m[2] = 6; wr32(m + 4, dhcp_xid); wr16(m + 10, 0x8000);
    memcpy(m + 28, mac, 6);
    wr32(m + 236, 0x63825363);                            // "cookie" mágica de DHCP
    int o = 240;
    m[o++] = 53; m[o++] = 1; m[o++] = (u8)type;
    if (type == 3) { m[o++] = 50; m[o++] = 4; wr32(m + o, dhcp_offer); o += 4; m[o++] = 54; m[o++] = 4; wr32(m + o, dhcp_server); o += 4; }
    m[o++] = 55; m[o++] = 3; m[o++] = 1; m[o++] = 3; m[o++] = 6;   // pedir: máscara, router, DNS
    m[o++] = 255;
    u32 save = my_ip; my_ip = 0;
    udp_send(0xFFFFFFFF, 68, 67, m, (u32)o);
    my_ip = save;
}
static void dhcp_input(const u8 *m, u32 n) {
    if (n < 240 || m[0] != 2 || rd32(m + 4) != dhcp_xid || rd32(m + 236) != 0x63825363) return;
    int type = 0; u32 mask = 0, gw = 0, dns = 0, srv = 0;
    for (u32 o = 240; o + 1 < n && m[o] != 255; ) {
        if (m[o] == 0) { o++; continue; }
        u8 t = m[o], l = m[o + 1];
        if (o + 2 + l > n) break;
        const u8 *v = m + o + 2;
        if (t == 53 && l >= 1) type = v[0];
        else if (t == 1 && l >= 4) mask = rd32(v);
        else if (t == 3 && l >= 4) gw = rd32(v);
        else if (t == 6 && l >= 4) dns = rd32(v);
        else if (t == 54 && l >= 4) srv = rd32(v);
        o += 2 + l;
    }
    if (type == 2 && dhcp_state == 1) { dhcp_offer = rd32(m + 16); dhcp_server = srv; dhcp_state = 2; dhcp_send(3); dhcp_t = now_ms(); }
    else if (type == 5 && dhcp_state == 2) {
        my_ip = rd32(m + 16); my_mask = mask ? mask : 0xFFFFFF00; my_gw = gw; my_dns = dns ? dns : gw;
        dhcp_state = 3;
        arp_send(1, 0, my_gw);                            // conocer ya la MAC del router
        kprintf("[ OK ] Red: IP %u.%u.%u.%u (DHCP), router %u.%u.%u.%u\n",
                (u64)(my_ip >> 24), (u64)(my_ip >> 16 & 255), (u64)(my_ip >> 8 & 255), (u64)(my_ip & 255),
                (u64)(my_gw >> 24), (u64)(my_gw >> 16 & 255), (u64)(my_gw >> 8 & 255), (u64)(my_gw & 255));
    }
}

// ---- DNS: nombres -> IP (con caché) ----
#define NDNS 16
static struct { char name[64]; u32 ip; int state; u16 id; u64 t; int tries; } dns[NDNS];   // state 1 pendiente, 2 ok, -1 error
static void dns_query(int i) {
    u8 q[300]; int o = 12;
    memset(q, 0, 12); wr16(q, dns[i].id); wr16(q + 2, 0x0100); wr16(q + 4, 1);
    const char *nm = dns[i].name;
    while (*nm) {                                         // "www.ejemplo.com" -> 3www7ejemplo3com0
        int l = 0; while (nm[l] && nm[l] != '.') l++;
        if (l == 0 || l > 63 || o + l + 2 > 280) { dns[i].state = -1; return; }
        q[o++] = (u8)l; memcpy(q + o, nm, (u64)l); o += l; nm += l; if (*nm == '.') nm++;
    }
    q[o++] = 0; wr16(q + o, 1); wr16(q + o + 2, 1); o += 4;
    udp_send(my_dns, 5353, 53, q, (u32)o);
    dns[i].t = now_ms(); dns[i].tries++;
}
static u32 dns_skip(const u8 *m, u32 n, u32 o) {        // saltar un nombre (con compresión)
    while (o < n) { u8 l = m[o]; if (l == 0) return o + 1; if ((l & 0xC0) == 0xC0) return o + 2; o += 1 + l; }
    return n;
}
static void dns_input(const u8 *m, u32 n) {
    if (n < 12) return;
    u16 id = rd16(m);
    for (int i = 0; i < NDNS; i++) {
        if (dns[i].state != 1 || dns[i].id != id) continue;
        u16 qd = rd16(m + 4), an = rd16(m + 6);
        if ((rd16(m + 2) & 0xF) != 0) { dns[i].state = -1; return; }   // NXDOMAIN, etc.
        u32 o = 12;
        for (u16 k = 0; k < qd && o < n; k++) o = dns_skip(m, n, o) + 4;
        for (u16 k = 0; k < an && o < n; k++) {
            o = dns_skip(m, n, o);
            if (o + 10 > n) break;
            u16 type = rd16(m + o), len = rd16(m + o + 8);
            if (type == 1 && len == 4 && o + 14 <= n) { dns[i].ip = rd32(m + o + 10); dns[i].state = 2; return; }
            o += 10 + len;                                  // CNAME u otros: seguir buscando una A
        }
        dns[i].state = -1;
        return;
    }
}

// ---- TCP ----
#define NSOCK 32                                          // la web abre varias a la vez (página, imágenes, conexiones en reserva)
#define RXB (64 * 1024)
#define TXB (16 * 1024)
enum { T_FREE, T_SYN, T_EST, T_FIN_WAIT, T_CLOSED_PEER, T_DONE, T_ERR };
struct sock {
    int st, err; u32 rip; u16 rport, lport;
    u32 snd_una, snd_nxt, rcv_nxt, peer_win;
    u8 *rxb; u32 rx_head, rx_len;                         // datos recibidos aún no leídos
    u8 *txb; u32 tx_len;                                  // datos enviados aún sin ACK (desde snd_una)
    u64 rto_t; int tries; int fin_sent;
    int syn_retry;                                        // reintentos tras un RST al SYN
    u64 used;                                             // última vez que su dueño la tocó (para recuperar las abandonadas)
};
static struct sock socks[NSOCK];
// Puerto local de cada conexión: al azar (49152-65000) y sin repetir uno en uso. Antes se empezaba siempre en 49152,
// y al reiniciar Bega se repetían los puertos del arranque anterior: el servidor (o el router) aún los recordaba y
// contestaba con RST («El servidor no acepta la conexión»).
static u16 pick_port(void) {
    for (int k = 0; k < 64; k++) {
        u16 p = (u16)(49152 + (u32)arch_random() % 15848);
        int used = 0; for (int i = 0; i < NSOCK; i++) if (socks[i].st != T_FREE && socks[i].lport == p) used = 1;
        if (!used) return p;
    }
    return (u16)(49152 + (u32)arch_time_ns() % 15848);
}

static void tcp_out(struct sock *s, u8 flags, u32 seq, const u8 *data, u32 n) {
    u8 *t = frame + 34;
    wr16(t, s->lport); wr16(t + 2, s->rport); wr32(t + 4, seq); wr32(t + 8, s->rcv_nxt);
    t[12] = 5 << 4; t[13] = flags;
    u32 win = RXB - s->rx_len; wr16(t + 14, (u16)(win > 65535 ? 65535 : win));
    wr16(t + 16, 0); wr16(t + 18, 0);
    if (flags & 2) { t[12] = 6 << 4; t[20] = 2; t[21] = 4; wr16(t + 22, 1400); }   // SYN: MSS 1400
    u32 hl = (t[12] >> 4) * 4u;
    if (n) memcpy(t + hl, data, n);
    wr16(t + 16, l4sum(my_ip, s->rip, 6, t, hl + n));
    ip_send(s->rip, 6, hl + n);
}
// Enviar lo que quepa de lo pendiente (ventana del otro lado, segmentos de 1400)
static void tcp_push(struct sock *s) {
    u32 sent = s->snd_nxt - s->snd_una;
    while (sent < s->tx_len && sent < s->peer_win) {
        u32 n = s->tx_len - sent; if (n > 1400) n = 1400;
        if (sent + n > s->peer_win) n = s->peer_win - sent;
        if (!n) break;
        tcp_out(s, 0x18, s->snd_nxt, s->txb + sent, n);   // PSH+ACK
        s->snd_nxt += n; sent += n;
        s->rto_t = now_ms() + 600;
    }
}
static void tcp_input(u32 src, const u8 *t, u32 n) {
    if (n < 20) return;
    u16 sp = rd16(t), dp = rd16(t + 2);
    u32 seq = rd32(t + 4), ack = rd32(t + 8); u8 fl = t[13];
    u32 hl = (t[12] >> 4) * 4u;
    if (hl < 20 || hl > n) return;
    const u8 *data = t + hl; u32 dl = n - hl;
    struct sock *s = 0;
    for (int i = 0; i < NSOCK; i++) if (socks[i].st != T_FREE && socks[i].lport == dp && socks[i].rport == sp && socks[i].rip == src) s = &socks[i];
    if (!s) return;
    if (fl & 4) {                                          // RST: conexión rechazada/cortada
        if (s->st == T_SYN && s->syn_retry < 2) {          // rechazo al primer paquete: otro puerto y otra vez (el viejo lo recordaban)
            s->syn_retry++; s->lport = pick_port();
            u32 iss = (u32)arch_random() ^ (u32)arch_time_ns();
            s->snd_una = iss; s->snd_nxt = iss; s->tries = 0;
            tcp_out(s, 0x02, iss, 0, 0); s->snd_nxt = iss + 1; s->rto_t = now_ms() + 1000;
            return;
        }
        s->st = T_ERR; s->err = -1; return;
    }
    if (s->st == T_SYN) {
        if ((fl & 0x12) == 0x12 && ack == s->snd_nxt) {   // SYN+ACK
            s->rcv_nxt = seq + 1; s->snd_una = ack; s->peer_win = rd16(t + 14);
            s->st = T_EST; s->tries = 0;
            tcp_out(s, 0x10, s->snd_nxt, 0, 0);
            tcp_push(s);
        }
        return;
    }
    if (fl & 0x10) {                                      // ACK: liberar lo confirmado
        u32 acked = ack - s->snd_una;
        if (acked && acked <= s->snd_nxt - s->snd_una) {
            u32 dlen = acked > s->tx_len ? s->tx_len : acked;
            memmove(s->txb, s->txb + dlen, s->tx_len - dlen);
            s->tx_len -= dlen; s->snd_una = ack; s->tries = 0;
            s->rto_t = s->snd_una == s->snd_nxt ? 0 : now_ms() + 600;
        }
        s->peer_win = rd16(t + 14);
        if (s->peer_win < 1400 && s->snd_una == s->snd_nxt) s->peer_win = 1400;
        tcp_push(s);
    }
    if (dl && seq == s->rcv_nxt) {                        // datos en orden: guardarlos
        u32 room = RXB - s->rx_len, take = dl < room ? dl : room;
        for (u32 i = 0; i < take; i++) s->rxb[(s->rx_head + s->rx_len + i) % RXB] = data[i];
        s->rx_len += take; s->rcv_nxt += take;
        if (take == dl && (fl & 1)) { s->rcv_nxt++; if (s->st == T_EST) s->st = T_CLOSED_PEER; else s->st = T_DONE; }
        tcp_out(s, 0x10, s->snd_nxt, 0, 0);
    } else if (!dl && (fl & 1) && seq == s->rcv_nxt) {    // FIN sin datos
        s->rcv_nxt++;
        s->st = s->st == T_EST ? T_CLOSED_PEER : T_DONE;
        tcp_out(s, 0x10, s->snd_nxt, 0, 0);
    } else if (dl) tcp_out(s, 0x10, s->snd_nxt, 0, 0);    // fuera de orden: repetir nuestro ACK
}

// ---- Recepción de tramas ----
static void eth_input(const u8 *f, u32 len) {
    if (len < 14) return;
    u16 type = rd16(f + 12);
    if (type == 0x0806) { arp_input(f + 14, len - 14); return; }
    if (type != 0x0800 || len < 34) return;
    const u8 *ip = f + 14;
    u32 ihl = (ip[0] & 15) * 4u, tot = rd16(ip + 2);
    if ((ip[0] >> 4) != 4 || ihl < 20 || tot < ihl || 14 + tot > len) return;
    if (rd16(ip + 6) & 0x3FFF) return;                    // fragmentos: no soportados
    u32 src = rd32(ip + 12), dst = rd32(ip + 16);
    if (my_ip && dst != my_ip && dst != 0xFFFFFFFF) return;
    if (src && !arp_lookup(src) && (src & my_mask) == (my_ip & my_mask)) arp_store(src, f + 6);
    const u8 *p = ip + ihl; u32 pl = tot - ihl;
    if (ip[9] == 1 && pl >= 8 && p[0] == 8 && my_ip) {   // ping: responder
        u8 *r = frame + 34; if (pl > 1400) return;
        memcpy(r, p, pl); r[0] = 0; wr16(r + 2, 0); wr16(r + 2, csum(r, pl, 0));
        ip_send(src, 1, pl);
    } else if (ip[9] == 17 && pl >= 8) {
        u16 dp = rd16(p + 2); u32 ul = rd16(p + 4);
        if (ul < 8 || ul > pl) return;
        if (dp == 68) dhcp_input(p + 8, ul - 8);
        else if (dp == 5353) dns_input(p + 8, ul - 8);
    } else if (ip[9] == 6 && my_ip) tcp_input(src, p, pl);
}

// ---- Tarea de red: revisar la tarjeta y los temporizadores ----
static void net_task(void *arg) {
    (void)arg;
    dhcp_xid = (u32)arch_random(); dhcp_state = 1; dhcp_t = 0;
    for (;;) {
        { LOCK();
          link_up = (R(0x08) & 2) != 0;
          for (int k = 0; k < NRX; k++) {                 // paquetes recibidos
              struct rxd *d = &rx[rx_cur];
              if (!(d->status & 1)) break;
              if ((d->status & 2) && !d->err && d->len <= 1514) { eth_input(rxbuf[rx_cur], d->len); pool_mix(arch_time_ns() ^ d->csum); }
              d->status = 0;
              __atomic_thread_fence(__ATOMIC_SEQ_CST);
              R(0x2818) = rx_cur;
              rx_cur = (rx_cur + 1) % NRX;
          }
          u64 t = now_ms();
          if (dhcp_state && dhcp_state < 3 && t - dhcp_t > 2000) {   // (re)intentar DHCP
              dhcp_state = 1; dhcp_send(1); dhcp_t = t;
          }
          for (int i = 0; i < NDNS; i++)
              if (dns[i].state == 1 && t - dns[i].t > 1500) { if (dns[i].tries >= 4) dns[i].state = -1; else dns_query(i); }
          for (int i = 0; i < NSOCK; i++) {               // retransmisiones TCP
              struct sock *s = &socks[i];
              if (s->st == T_SYN && t >= s->rto_t) {
                  if (++s->tries > 6) { s->st = T_ERR; s->err = -2; continue; }
                  tcp_out(s, 0x02, s->snd_una, 0, 0); s->rto_t = t + 1000;
              } else if ((s->st == T_EST || s->st == T_CLOSED_PEER) && s->rto_t && t >= s->rto_t && s->snd_nxt != s->snd_una) {
                  if (++s->tries > 8) { s->st = T_ERR; s->err = -2; continue; }
                  s->snd_nxt = s->snd_una; tcp_push(s);     // reenviar desde lo no confirmado
                  s->rto_t = t + 600u * (u32)s->tries;
              }
          }
          UNLOCK(); }
        task_sleep(1);
    }
}

void net_init(void) {
    pci_foreach(e1000_found);
    if (have_nic) task_create("red", net_task, NULL, 2, ANY_CPU);
}

// ======================= Llamadas al sistema =======================
struct net_status { u8 mac[6], link, have_ip; u32 ip, mask, gw, dns; char nic[32]; };
enum { NET_STATUS, NET_RESOLVE, NET_CONNECT, NET_SEND, NET_RECV, NET_STATE, NET_CLOSE, NET_RANDOM };

static long resolve(const char *name) {
    u32 ip = 0, part = 0, dots = 0; int numeric = 1;      // ¿ya es una IP?
    for (const char *c = name; *c; c++) {
        if (*c == '.') { if (part > 255) numeric = 0; ip = ip << 8 | part; part = 0; dots++; }
        else if (*c >= '0' && *c <= '9') part = part * 10 + (u32)(*c - '0');
        else numeric = 0;
    }
    if (numeric && dots == 3 && part <= 255) return (long)(ip << 8 | part);
    if (!my_ip) return E_AGAIN;
    int free = -1, oldest = 0;
    for (int i = 0; i < NDNS; i++) {
        if (dns[i].state && !strcmp(dns[i].name, name)) {
            if (dns[i].state == 2) return (long)dns[i].ip;
            if (dns[i].state == 1) return E_AGAIN;
            if (now_ms() - dns[i].t < 3000) return E_FAULT;   // falló hace poco
            free = i; break;
        }
        if (!dns[i].state && free < 0) free = i;
        if (dns[i].t < dns[oldest].t) oldest = i;
    }
    if (free < 0) free = oldest;
    u32 l = 0; while (name[l] && l < 63) { dns[free].name[l] = name[l]; l++; } dns[free].name[l] = 0;
    dns[free].state = 1; dns[free].tries = 0; dns[free].id = (u16)arch_random();
    dns_query(free);
    return E_AGAIN;
}

long sys_net(struct proc *p, u64 h, u64 opsock, u64 a, u64 b) {
    if (h >= MAX_HANDLES || !p->handles[h].obj || p->handles[h].obj->type != OBJ_NET) return E_BADHANDLE;
    if ((p->handles[h].rights & (R_READ | R_WRITE)) != (R_READ | R_WRITE)) return E_DENIED;
    u32 op = opsock & 0xFF, si = (u32)(opsock >> 8);
    if (op == NET_STATUS) {
        struct net_status st; memset(&st, 0, sizeof st);
        { LOCK(); memcpy(st.mac, mac, 6); st.link = (u8)link_up; st.have_ip = my_ip != 0;
          st.ip = my_ip; st.mask = my_mask; st.gw = my_gw; st.dns = my_dns; memcpy(st.nic, nic_name, 32); UNLOCK(); }
        if (!have_nic) memcpy(st.nic, "ninguna", 8);
        return user_copy_out(p, a, &st, sizeof st) ? 0 : E_FAULT;
    }
    if (op == NET_RANDOM) {
        u8 out[64];
        { LOCK();
          for (int k = 0; k < 2; k++) { pool_mix((u64)k); u8 b[33]; memcpy(b, pool, 32); b[32] = 0xA5; sha256(b, 33, out + 32 * k); }
          UNLOCK(); }
        if (b > 64) b = 64;
        return user_copy_out(p, a, out, b) ? 0 : E_FAULT;
    }
    if (!have_nic) return E_NOSYS;
    if (op == NET_RESOLVE) {
        char name[64]; if (b == 0 || b > 63 || !user_copy_in(p, name, a, b)) return E_FAULT;
        name[b] = 0;
        long r; { LOCK(); r = resolve(name); UNLOCK(); }
        return r;
    }
    if (op == NET_CONNECT) {
        if (!my_ip) return E_AGAIN;
        long r = E_QUOTA;
        { LOCK();
          int any = 0; for (int i = 0; i < NSOCK; i++) if (socks[i].st == T_FREE) any = 1;
          if (!any) {                                     // todas ocupadas: recuperar la que lleva más rato sin que nadie la use (> 2 min),
              int old = -1; u64 now = now_ms();           // p. ej. las de una interfaz que se cayó y se volvió a levantar
              for (int i = 0; i < NSOCK; i++) if (now - socks[i].used > 120000 && (old < 0 || socks[i].used < socks[old].used)) old = i;
              if (old >= 0) { struct sock *o = &socks[old]; if (o->st == T_EST || o->st == T_CLOSED_PEER) tcp_out(o, 0x14, o->snd_nxt, 0, 0); o->st = T_FREE; }   // RST
          }
          for (int i = 0; i < NSOCK; i++) if (socks[i].st == T_FREE) {
              struct sock *s = &socks[i];
              if (!s->rxb) { s->rxb = kmalloc(RXB); s->txb = kmalloc(TXB); }
              if (!s->rxb || !s->txb) break;
              s->st = T_SYN; s->err = 0; s->rip = (u32)a; s->rport = (u16)b; s->st = T_FREE; s->lport = pick_port(); s->st = T_SYN; s->syn_retry = 0;
              u32 iss = (u32)arch_random() ^ (u32)arch_time_ns();
              s->snd_una = iss; s->snd_nxt = iss; s->rcv_nxt = 0; s->peer_win = 1400;
              s->rx_head = s->rx_len = 0; s->tx_len = 0; s->tries = 0; s->fin_sent = 0; s->used = now_ms();
              tcp_out(s, 0x02, iss, 0, 0);
              s->snd_nxt = iss + 1;                       // el SYN ocupa 1 número de secuencia
              s->rto_t = now_ms() + 1000;
              r = i; break;
          }
          UNLOCK(); }
        return r;
    }
    if (si >= NSOCK || socks[si].st == T_FREE) return E_BADHANDLE;
    struct sock *s = &socks[si];
    s->used = now_ms();
    if (op == NET_STATE) { long r; { LOCK(); r = s->st == T_SYN ? 0 : s->st == T_EST ? 1 : s->st == T_ERR ? s->err : 2; UNLOCK(); } return r; }
    if (op == NET_SEND) {
        u8 tmp[2048]; if (b > sizeof tmp) b = sizeof tmp;
        if (!user_copy_in(p, tmp, a, b)) return E_FAULT;
        long r; { LOCK();
          if (s->st != T_EST) r = E_CLOSED;
          else { u32 room = TXB - s->tx_len, n = (u32)b < room ? (u32)b : room;
                 memcpy(s->txb + s->tx_len, tmp, n); s->tx_len += n; tcp_push(s); r = n; }
          UNLOCK(); }
        return r;
    }
    if (op == NET_RECV) {
        u8 tmp[4096]; long r;
        if (b > sizeof tmp) b = sizeof tmp;
        { LOCK();
          if (s->rx_len) {
              u32 n = s->rx_len < b ? s->rx_len : (u32)b;
              for (u32 i = 0; i < n; i++) tmp[i] = s->rxb[(s->rx_head + i) % RXB];
              s->rx_head = (s->rx_head + n) % RXB; s->rx_len -= n; r = n;
              if (s->rx_len + n > RXB / 2 && s->rx_len <= RXB / 2) tcp_out(s, 0x10, s->snd_nxt, 0, 0);   // ventana reabierta
          } else r = (s->st == T_EST || s->st == T_SYN) ? E_AGAIN : s->st == T_ERR ? s->err : 0;   // 0 = fin
          UNLOCK(); }
        if (r > 0 && !user_copy_out(p, a, tmp, (u64)r)) return E_FAULT;
        return r;
    }
    if (op == NET_CLOSE) {
        { LOCK();
          if (s->st == T_EST || s->st == T_CLOSED_PEER) tcp_out(s, 0x11, s->snd_nxt, 0, 0);   // FIN+ACK
          s->st = T_FREE;
          UNLOCK(); }
        return 0;
    }
    return E_NOSYS;
}
const char *net_nic_name(void) { return have_nic ? nic_name : 0; }
