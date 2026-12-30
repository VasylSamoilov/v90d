/* CCP (RFC 1962) with Deflate (RFC 1979), MPPC (RFC 2118) and MPPE
 * (RFC 3078) negotiation, and the reset exchange. */
#include "ppp_int.h"

/* ---------------------------------------------------------------- */
/* CCP (RFC 1962)
 *
 * An option in a Configure-Request names an algorithm the sender of the
 * request is willing to decompress (RFC 1962 section 4). So our request
 * is about the direction we receive and the peer's request about the
 * direction we transmit; the two are settled independently and may come
 * out different, or one of them empty.
 *
 * Our request carries one algorithm at a time: PPP Deflate, then the same
 * under its draft number, then MPPC, each dropped when the peer rejects
 * it; in the end an empty request (nothing compressed towards us). That
 * way an Ack never leaves open which algorithm the peer will use.
 *
 * Of the peer's request we take one option: Deflate before Deflate under
 * the draft number before MPPC. Everything else in it is rejected, so the
 * peer comes back with that one alone and gets its Ack. */

static unsigned comp_of(unsigned opt)
{
    return opt == CCP_OPT_MPPC ? PPP_COMP_MPPC : opt ? PPP_COMP_DEFLATE : PPP_COMP_NONE;
}

/* MPPE key lengths, strongest first: the strength of a key bit, and the
 * strongest one in a set of them */
static int mppe_rank(uint32_t bit)
{
    return bit == MPPE_BIT_S ? 3 : bit == MPPE_BIT_M ? 2 : bit == MPPE_BIT_L ? 1 : 0;
}

static uint32_t mppe_best(uint32_t v)
{
    return v & MPPE_BIT_S ? MPPE_BIT_S : v & MPPE_BIT_M ? MPPE_BIT_M : v & MPPE_BIT_L ? MPPE_BIT_L : 0;
}

/* encryption required: by the settings, or by this login */
int mppe_need(const ppp_t *p)
{
    return p->cfg.encrypt || p->login_mppe;
}

/* the key length bits of a set of PPP_MPPE_LEN_*, 0 = all */
static uint32_t len_bits(unsigned l)
{
    return !l ? MPPE_KEYS : (l & PPP_MPPE_LEN_128 ? MPPE_BIT_S : 0) |
                            (l & PPP_MPPE_LEN_56 ? MPPE_BIT_M : 0) |
                            (l & PPP_MPPE_LEN_40 ? MPPE_BIT_L : 0);
}

/* the key length bits that the settings and this login both allow */
uint32_t mppe_allowed(const ppp_t *p)
{
    return len_bits(p->cfg.mppe_lens) & len_bits(p->login_lens);
}

/* the length we ask for until the peer shows what it has. 56-bit keys are
 * named only to a peer that has named them, since some have no such keys:
 * where nothing else is allowed it is 0, and nothing is asked for yet. */
uint32_t mppe_first(const ppp_t *p)
{
    return mppe_best(mppe_allowed(p) & ~MPPE_BIT_M);
}

/* the compressors that may be agreed: none where encryption is required,
 * since compression alone would leave the packets in the clear */
static unsigned comp_allowed(const ppp_t *p)
{
    return mppe_need(p) ? 0 : p->cfg.comp;
}

/* MPPC inside MPPE: the packets are compressed and then encrypted, so it is
 * good under required encryption too. Each direction has it or not by its
 * own request, as RFC 1962 has it. */
static int mppc_inside(const ppp_t *p)
{
    return (p->cfg.comp & PPP_COMP_MPPC) != 0;
}

/* whether our next request for MPPE asks for MPPC as well: only a peer that
 * has shown it does both is asked, since one that does MPPE alone may take
 * the unknown bit for a reason to refuse */
static int mppc_want(const ppp_t *p)
{
    return mppc_inside(p) && !p->cfg.comp_no_rx && p->mppc_asked && !p->mppc_refused;
}

/* The peer has shown which key lengths it has. Its own Configure-Request
 * says so with authority: the length becomes the strongest it offers (and
 * that is the floor from then on). A Nak (one frame anyone on the line
 * could inject) may only bring the length down to a shorter one the peer
 * offers, never below the strongest of its own request: a peer that asked
 * for 128-bit is not talked down to 40. */
static void mppe_settle(ppp_t *p, uint32_t v, int request)
{
    uint32_t best = mppe_best(v & mppe_allowed(p));
    if (!best)
        return;                 /* nothing in it that this login may use */
    if (request) {
        /* the floor only ever rises: a later request that claims less
         * than an earlier one offered (one injected, say) changes nothing */
        if (mppe_rank(best) >= mppe_rank(p->mppe_floor)) {
            p->mppe_key = best;
            p->mppe_floor = best;
        }
        return;
    }
    if (!(v & p->mppe_key) && mppe_rank(best) < mppe_rank(p->mppe_key) &&
        mppe_rank(best) >= mppe_rank(p->mppe_floor))
        p->mppe_key = best;
}

/* whether CCP is spoken at all: for compression, or for MPPE once the keys
 * are in hand (MPPE is negotiated inside CCP) */
int ccp_wanted(const ppp_t *p)
{
    return p->cfg.comp != 0 || p->mppe_have;
}

/* On request: does this option-18 value ask for encryption? It names an
 * MPPE key length, and the keys are in hand. MPPC asked as well does not
 * change that: a client may ask for both at once and hang up when it is
 * Nak'd toward MPPC alone, and one that leaves encryption to us asks for
 * MPPC only. It gets both, or MPPE alone where MPPC is off. A client that
 * names only lengths the settings do not allow has not asked; where it is the
 * login that does not allow them, nothing goes in the clear. */
static int mppe_asks(const ppp_t *p, uint32_t v)
{
    return (v & len_bits(p->cfg.mppe_lens)) && p->mppe_have;
}

/* MPPE is what our request carries and what we take: encryption required,
 * or (on request, the default) the caller has asked for it; with the keys
 * of an MS-CHAPv2 login either way */
static int mppe_want(const ppp_t *p)
{
    return p->mppe_have && (mppe_need(p) || p->mppe_asked);
}

/* nothing in the clear: encryption required, a caller that has asked for
 * it, or MPPE that has run (a CCP gone down must not leave the clear) */
int mppe_hold(const ppp_t *p)
{
    return mppe_need(p) || (p->mppe_asked && p->mppe_have) || p->mppe_started;
}

unsigned cw_bit(unsigned opt)
{
    return opt == CCP_OPT_DEFLATE ? 1u : opt == CCP_OPT_DEFLATE_DRAFT ? 2u : 4u;
}

/* the next algorithm to ask the peer for, 0 when none is left */
static void ccp_pick(ppp_t *p)
{
    static const uint8_t order[3] = { CCP_OPT_DEFLATE, CCP_OPT_DEFLATE_DRAFT, CCP_OPT_MPPC };
    int i;

    p->cw_opt = 0;
    p->cw_naks = 0;
    /* set again by ccp_build_cr if the new wish is MPPE: an MPPE request the
     * peer refused must not count as agreed when CCP opens on another one */
    p->cw_mppe = 0;
    if (p->cfg.comp_no_rx && !mppe_want(p))
        return;
    /* MPPE, when it is wanted, before any compression: the caller asked */
    if (mppe_want(p) && p->mppe_key && !(p->cw_tried & cw_bit(CCP_OPT_MPPC))) {
        p->cw_opt = CCP_OPT_MPPC;
        return;
    }
    for (i = 0; i < 3; i++) {
        unsigned opt = order[i];
        int want = (comp_allowed(p) & comp_of(opt)) != 0;
        if (mppe_want(p))
            want = 0;               /* MPPE or nothing */
        if (want && !(p->cw_tried & cw_bit(opt))) {
            p->cw_opt = opt;
            return;
        }
    }
}

static void ccp_drop_wish(ppp_t *p)
{
    if (p->cw_opt)
        p->cw_tried |= (uint8_t)cw_bit(p->cw_opt);
    ccp_pick(p);
}

static void ccp_reset(ppp_fsm_t *f)
{
    ppp_t *p = (ppp_t *)f->ctx;

    /* what the peer refused earlier in this session stays refused */
    p->cw_wbits = p->cfg.deflate_wbits;
    p->cw_mppe = p->cpend_mppe = 0;
    ccp_pick(p);
}

static size_t ccp_build_cr(ppp_fsm_t *f, uint8_t *o, size_t max)
{
    ppp_t *p = (ppp_t *)f->ctx;

    (void)max;
    if (p->cw_opt == CCP_OPT_MPPC) {
        /* option 18: MPPE 128-bit when we encrypt and have keys (RFC 3078;
         * stateless unless the peer has asked for stateful), otherwise MPPC
         * (RFC 2118 section 2) */
        o[0] = CCP_OPT_MPPC;
        o[1] = 6;
        p->cw_mppe = (uint8_t)mppe_want(p);
        /* the mode is that of this request: what an Ack of it agrees */
        p->cw_mppe_h = p->cw_want_h;
        p->cw_mppe_key = p->mppe_key;
        p->cw_mppc = (uint8_t)(p->cw_mppe && mppc_want(p));
        put32(o + 2, p->cw_mppe ? (p->mppe_key | (p->cw_mppe_h ? MPPE_BIT_H : 0) | (p->cw_mppc ? MPPC_BIT : 0))
                                : MPPC_BIT);
        return 6;
    }
    if (p->cw_opt) {
        /* RFC 1979 section 3: window (log2 - 8) and method in one octet,
         * then MBZ and the check method, both zero. Four octets in all,
         * as the figure there shows (its text says "Length 3"). */
        o[0] = p->cw_opt;
        o[1] = 4;
        o[2] = (uint8_t)((p->cw_wbits - 8) << 4 | DEFLATE_METHOD);
        o[3] = 0;
        return 4;
    }
    return 0;
}

static int ccp_judge(ppp_t *p, uint8_t type, const uint8_t *val, size_t vlen,
                     uint8_t *sugg, size_t *slen)
{
    /* RFC 1962 section 4: an option we do not know MUST be rejected; one
     * we know but will not use next to the one we chose is rejected too */
    if (type != p->cchosen)
        return PPP_CONF_REJ;
    if (type == CCP_OPT_MPPC) {
        /* Option 18 carries MPPC (RFC 2118) and/or the MPPE encryption bits
         * (RFC 3078). We accept MPPE at one key length, stateless or stateful
         * (when we encrypt and have keys), with MPPC inside it or not, or
         * plain MPPC; anything else is Nak'd toward what we do. Every copy of
         * the option is judged here, not only the one ccp_recv_cr chose, so
         * the length is checked here. */
        uint32_t v = vlen == 4 ? get32(val) : 0;
        if (vlen == 4) {
            /* for the log, whether or not we encrypt: what the peer asked */
            p->cnt.mppe_peer_req = v;
            p->cnt.mppe_seen |= PPP_MPPE_SEEN_REQ;
            /* on request: a caller that asks for MPPE (with the keys in
             * hand) gets it, and from now on nothing in the clear */
            if (mppe_asks(p, v) && !p->mppe_asked) {
                p->mppe_asked = 1;
                if (p->cw_opt != CCP_OPT_MPPC || !p->cw_mppe)
                    p->ccp_switch = 1;      /* our own request becomes MPPE */
            }
        }
        if (mppe_want(p)) {
            uint32_t h = v & MPPE_BIT_H, c = mppc_inside(p) && (v & MPPE_KEYS) ? v & MPPC_BIT : 0;
            if (vlen == 4 && (v & MPPE_KEYS) && !h)
                /* a peer that asks for stateful MPPE (Windows on a modem
                 * link) gets asked for the same from now on: it would Nak
                 * stateless down to it anyway */
                p->cw_want_h = 0;
            if (vlen == 4) {
                uint32_t before = p->mppe_key;
                mppe_settle(p, v, 1);
                if (!before && p->mppe_key)
                    p->ccp_switch = 1;      /* now ours can ask for it */
            }
            if (!p->mppe_key)
                return PPP_CONF_REJ;        /* no length to name in a Nak */
            if (c)
                p->mppc_asked = 1;
            if (vlen == 4 && (v & ~MPPE_BIT_H) == (p->mppe_key | c)) {
                p->cpend_opt = type;
                p->cpend_wbits = 0;
                p->cpend_mppe = 1;
                p->cpend_mppe_h = (uint8_t)(h != 0);
                p->cpend_mppe_key = p->mppe_key;
                p->cpend_mppc = (uint8_t)(c != 0);
                return PPP_CONF_ACK;
            }
            /* RFC 3078 section 2: Nak with the one key length we do, in the
             * mode the peer asked for, and MPPC if it asked and we have it;
             * the others and the obsolete D bit come off */
            if (mppc_want(p) && p->cw_opt == CCP_OPT_MPPC && p->cw_mppe && !p->cw_mppc)
                p->ccp_switch = 1;          /* our own request gets MPPC too */
            put32(sugg, p->mppe_key | h | c);
            *slen = 4;
            return PPP_CONF_NAK;
        }
        /* plain MPPC is a downgrade when encryption is required: only when
         * we are not encrypting do we accept compression alone */
        if ((comp_allowed(p) & PPP_COMP_MPPC) && v == MPPC_BIT) {
            p->cpend_opt = type;
            p->cpend_wbits = 0;
            p->cpend_mppe = 0;
            return PPP_CONF_ACK;
        }
        put32(sugg, MPPC_BIT);
        *slen = 4;
        return PPP_CONF_NAK;
    }
    /* PPP Deflate. The window is the most the peer's decompressor holds;
     * we may use less (RFC 1979 section 3), so any valid size is fine. */
    if (vlen == 2 && (val[0] & 0x0f) == DEFLATE_METHOD && val[1] == 0 &&
        (val[0] >> 4) + 8 <= 15) {
        p->cpend_opt = type;
        p->cpend_wbits = (uint8_t)((val[0] >> 4) + 8);
        return PPP_CONF_ACK;
    }
    sugg[0] = (uint8_t)((15 - 8) << 4 | DEFLATE_METHOD);
    if (vlen >= 1 && (val[0] >> 4) + 8 <= 15)
        sugg[0] = (uint8_t)((val[0] & 0xf0) | DEFLATE_METHOD);
    sugg[1] = 0;
    *slen = 2;
    return PPP_CONF_NAK;
}

static int ccp_recv_cr(ppp_fsm_t *f, const uint8_t *opts, size_t len,
                       uint8_t *out, size_t max, size_t *outlen)
{
    ppp_t *p = (ppp_t *)f->ctx;
    size_t pos = 0, vlen;
    uint8_t type;
    const uint8_t *val;
    int rank = 0;

    p->cpend_opt = 0;
    p->cpend_wbits = 0;
    p->cpend_mppe = 0;
    p->cchosen = 0;
    while (ppp_fsm_next_option(opts, len, &pos, &type, &val, &vlen)) {
        int r = 0;

        if (type == CCP_OPT_DEFLATE && (comp_allowed(p) & PPP_COMP_DEFLATE)) r = 3;
        else if (type == CCP_OPT_DEFLATE_DRAFT && (comp_allowed(p) & PPP_COMP_DEFLATE)) r = 2;
        else if (type == CCP_OPT_MPPC && vlen == 4 && mppe_asks(p, get32(val))) r = 4;  /* encryption first */
        else if (type == CCP_OPT_MPPC && vlen == 4 &&
                 ((comp_allowed(p) & PPP_COMP_MPPC) || mppe_want(p))) r = 1;
        if (r > rank) {
            rank = r;
            p->cchosen = type;
        }
    }
    return negotiate(p, f, ccp_judge, opts, len, out, max, outlen);
}

static void ccp_recv_nak(ppp_fsm_t *f, const uint8_t *opts, size_t len)
{
    ppp_t *p = (ppp_t *)f->ctx;
    size_t pos = 0, vlen;
    uint8_t type;
    const uint8_t *val;
    int ours = 0;

    while (ppp_fsm_next_option(opts, len, &pos, &type, &val, &vlen)) {
        if (type != p->cw_opt)
            continue;
        ours = 1;
        if (type == CCP_OPT_MPPC && p->cw_mppe) {
            /* RFC 3078 section 2: the Nak names the one MPPE setting the
             * peer will do. 128-bit in either mode is ours too: ask for
             * that. Without the S bit (40/56-bit only) it is not with us,
             * and with encryption required the link will end. */
            uint32_t v = vlen == 4 ? get32(val) : 0;
            if (vlen == 4) {
                p->cnt.mppe_peer_nak = v;
                p->cnt.mppe_seen |= PPP_MPPE_SEEN_NAK;
            }
            if (vlen == 4)
                mppe_settle(p, v, 0);
            if (p->cw_mppc && !(v & MPPC_BIT))
                p->mppc_refused = 1;        /* MPPE alone, then */
            else if (v & MPPC_BIT)
                p->mppc_asked = 1;
            if ((v & p->mppe_key) && ++p->cw_naks <= CW_NAK_LIMIT)
                p->cw_want_h = (uint8_t)((v & MPPE_BIT_H) != 0);
            else
                ccp_drop_wish(p);
            continue;
        }
        if (type != CCP_OPT_MPPC && vlen == 2 && (val[0] & 0x0f) == DEFLATE_METHOD &&
            val[1] == 0 && (val[0] >> 4) + 8 <= p->cw_wbits) {
            /* the peer compresses with a smaller window than we offered */
            p->cw_wbits = (uint8_t)((val[0] >> 4) + 8);
            if (++p->cw_naks > CW_NAK_LIMIT)
                ccp_drop_wish(p);
        } else {
            /* a larger window than we have, another method, or MPPC with
             * bits we do not do: not with us */
            ccp_drop_wish(p);
        }
    }
    /* RFC 1962 section 4: a Nak lists what would be acceptable. If ours is
     * not in it, try the next one; the order gets to whatever it names. */
    if (!ours && len > 0)
        ccp_drop_wish(p);
}

static void ccp_recv_rej(ppp_fsm_t *f, const uint8_t *opts, size_t len)
{
    ppp_t *p = (ppp_t *)f->ctx;
    size_t pos = 0, vlen;
    uint8_t type;
    const uint8_t *val;

    while (ppp_fsm_next_option(opts, len, &pos, &type, &val, &vlen)) {
        if (type != p->cw_opt)
            continue;
        /* MPPE at a key length the peer has since shown it lacks (pppd
         * Rejects where Windows Naks): ask again at the one now settled */
        if (type == CCP_OPT_MPPC && p->cw_mppe && p->cw_mppe_key != p->mppe_key &&
            ++p->cw_naks <= CW_NAK_LIMIT)
            continue;
        if (type == CCP_OPT_MPPC && p->cw_mppc && !p->mppc_refused) {
            p->mppc_refused = 1;            /* once more, for MPPE alone */
            continue;
        }
        ccp_drop_wish(p);
    }
}

/* option 18 as one direction agreed it */
static uint32_t mppe_agreed(uint32_t key, int stateless, int mppc)
{
    return key | (stateless ? MPPE_BIT_H : 0) | (mppc ? MPPC_BIT : 0);
}

static void ccp_up(ppp_fsm_t *f)
{
    ppp_t *p = (ppp_t *)f->ctx;

    /* MPPE is symmetric: only when both directions agreed it (and the keys
     * are in hand) do we encrypt, keying both from the MS-CHAPv2 master keys.
     * Otherwise the option-18 result is MPPC, settled below. */
    if (p->cw_mppe && p->cpend_mppe && p->mppe_have) {
        uint32_t to = mppe_agreed(p->cpend_mppe_key, p->cpend_mppe_h, p->cpend_mppc);
        uint32_t from = mppe_agreed(p->cw_mppe_key, p->cw_mppe_h, p->cw_mppc);

        /* The master keys are used once in an authentication: started from
         * them again, MPPE would send new data under the same key stream.
         * When the peer has negotiated CCP again, key, count and history go
         * on where they were, if both options are the same; if not, the link
         * ends. */
        if (p->mppe_started) {
            if (to != p->mppe_to || from != p->mppe_from) {
                p->tx_alg = p->rx_alg = PPP_COMP_NONE;
                request_close(p, PPP_END_ENCRYPT_REQUIRED);
                return;
            }
            p->tx_mppc = p->cpend_mppc;
            p->rx_mppc = p->cw_mppc;
            p->tx_alg = p->rx_alg = PPP_COMP_MPPE;
            p->enc_wait_ms = 0;
            p->cnt.ccp_opens++;
            if (p->cnt.mppe_again < 255) p->cnt.mppe_again++;
            return;
        }
        if (p->cw_mppe_key != p->cpend_mppe_key) {
            /* our request was Acked at one key length and the peer's at
             * another (it showed its shorter keys only after Acking ours):
             * MPPE is one length both ways, so ask again at the one now
             * settled, before anything is keyed */
            p->tx_alg = p->rx_alg = PPP_COMP_NONE;
            p->ccp_redo = 1;
            return;
        }
        /* RFC 3079 3.3: the short keys are the first 8 octets of the
         * master start keys, their first octets then forced (3.4) */
        ppp_mppe_begin(&p->mppe, p->mppe_key == MPPE_BIT_S ? p->mppe_send : p->mppe_short_send,
                       p->mppe_key == MPPE_BIT_S ? p->mppe_recv : p->mppe_short_recv,
                       p->mppe_key == MPPE_BIT_S ? 16 : 8,
                       p->mppe_key == MPPE_BIT_M ? PPP_MPPE_FORCE_56
                       : p->mppe_key == MPPE_BIT_L ? PPP_MPPE_FORCE_40 : PPP_MPPE_FORCE_NONE);
        p->cnt.mppe_keybits = (uint8_t)(p->mppe_key == MPPE_BIT_S ? 128 : p->mppe_key == MPPE_BIT_M ? 56 : 40);
        p->cnt.mppe_v1 = p->mppe_v1;
        /* the mode of each direction is the one its Ack agreed: the peer's
         * request is our transmit direction, ours our receive */
        ppp_mppe_stateful(&p->mppe, !p->cpend_mppe_h, !p->cw_mppe_h);
        p->cnt.mppe_stateful = (uint8_t)((p->cpend_mppe_h ? 0 : 1) | (p->cw_mppe_h ? 0 : 2));
        p->tx_mppc = p->cpend_mppc;
        p->rx_mppc = p->cw_mppc;
        if (p->tx_mppc) {
            ppp_mppc_enc_init(&p->cenc.m);
            ppp_mppe_tx_resync(&p->mppe);       /* the first packet has the A bit */
        }
        if (p->rx_mppc) {
            ppp_mppc_dec_init(&p->cdec.m);
            ppp_mppe_history(&p->mppe);
        }
        p->cnt.mppe_mppc = (uint8_t)(p->tx_mppc | p->rx_mppc << 1);
        p->mppe_started = 1;
        p->mppe_to = to;
        p->mppe_from = from;
        p->tx_alg = p->rx_alg = PPP_COMP_MPPE;
        p->tx_seq = p->rx_seq = 0;
        p->rx_wait = 0;
        p->comp_credit = PPP_MAX_MRU;
        p->cnt.ccp_opens++;
        p->cnt.comp_tx = p->cnt.comp_rx = PPP_COMP_MPPE;
        p->cnt.comp_tx_wbits = p->cnt.comp_rx_wbits = 0;
        return;
    }
    if (mppe_need(p)) {
        /* encryption is required but MPPE was not agreed both ways: fail
         * closed. Never fall back to compression or cleartext -- end the
         * link instead of carrying the caller's traffic unencrypted. */
        p->tx_alg = p->rx_alg = PPP_COMP_NONE;
        request_close(p, PPP_END_ENCRYPT_REQUIRED);
        return;
    }
    if (mppe_want(p)) {
        /* on request: the caller asked for MPPE, but CCP came up without it
         * both ways (it also Acked our compression): ask again with MPPE,
         * a few times, then end rather than carry its traffic in the clear */
        p->tx_alg = p->rx_alg = PPP_COMP_NONE;
        if (++p->mppe_redos > 3) {
            request_close(p, PPP_END_ENCRYPT_REQUIRED);
            return;
        }
        p->cw_tried &= (uint8_t)~cw_bit(CCP_OPT_MPPC);
        p->ccp_redo = 1;
        return;
    }
    p->tx_alg = (uint8_t)comp_of(p->cpend_opt);
    p->rx_alg = (uint8_t)comp_of(p->cw_opt);
    /* RFC 1979 2.1 / RFC 2118 3.1: both counts start at 0 with an empty history */
    p->tx_seq = p->rx_seq = 0;
    p->rx_wait = 0;
    p->comp_credit = PPP_MAX_MRU;
    p->cnt.ccp_opens++;
    if (p->tx_alg == PPP_COMP_DEFLATE) {
        ppp_deflate_enc_init(&p->cenc.d, p->cpend_wbits, NULL);
        p->cnt.comp_tx_wbits = p->cenc.d.wbits;
    } else if (p->tx_alg == PPP_COMP_MPPC) {
        ppp_mppc_enc_init(&p->cenc.m);
        p->cnt.comp_tx_wbits = 0;
    }
    if (p->rx_alg == PPP_COMP_DEFLATE) {
        ppp_deflate_dec_init(&p->cdec.d.s, p->cdec.d.win, p->cw_wbits);
        p->cnt.comp_rx_wbits = p->cw_wbits;
    } else if (p->rx_alg == PPP_COMP_MPPC) {
        ppp_mppc_dec_init(&p->cdec.m);
        p->cnt.comp_rx_wbits = 0;
    }
    if (p->tx_alg) p->cnt.comp_tx = p->tx_alg;
    if (p->rx_alg) p->cnt.comp_rx = p->rx_alg;
}

static void ccp_down(ppp_fsm_t *f)
{
    ppp_t *p = (ppp_t *)f->ctx;

    /* RFC 1962 2.1: compressed datagrams only while CCP is Opened */
    p->tx_alg = p->rx_alg = PPP_COMP_NONE;
    p->tx_mppc = p->rx_mppc = 0;
    p->rx_wait = 0;
    /* MPPE that has run waits for CCP to open again */
    if (!p->mppe_started)
        ppp_mppe_reset(&p->mppe);
}

/* Negotiate CCP anew from the Opened state (RFC 1979 section 2 allows
 * this in place of a Reset-Request; here it is the way out when resets
 * get no answer). */
void ccp_renegotiate(ppp_t *p)
{
    if (p->ccp.state != PPP_FSM_OPENED)
        return;
    ppp_fsm_down(&p->ccp);
    ppp_fsm_up(&p->ccp);
}

/* RFC 1962 3.1: the decompressor has lost step. Ask the peer to start its
 * compressor afresh; until it has, compressed packets are discarded. */
void comp_rx_error(ppp_t *p)
{
    ppp_vj_rx_lost(&p->vj);
    p->cnt.comp_rx_errors++;
    p->cnt.comp_rx_dropped++;
    if (p->ccp.rejected_codes & (1u << CCP_RESET_REQ)) {
        ccp_renegotiate(p);                 /* the peer has no Reset-Request */
        return;
    }
    p->rx_wait = 1;
    p->rr_id = ppp_fsm_new_id(&p->ccp);
    p->rr_tries = 1;
    p->rr_timer = p->cfg.comp_reset_ms ? p->cfg.comp_reset_ms : p->ccp.restart_ms;
    tx_cp_next(p, PPP_PROTO_CCP, CCP_RESET_REQ, p->rr_id);
}

/* RFC 1962 3.1: the request again, with the same identifier; when that has
 * been done often enough, CCP from the start */
void comp_reset_again(ppp_t *p)
{
    if (p->rr_tries >= RESET_TRIES) {
        ccp_renegotiate(p);
        return;
    }
    p->rr_tries++;
    p->rr_timer = p->cfg.comp_reset_ms ? p->cfg.comp_reset_ms : p->ccp.restart_ms;
    tx_cp_next(p, PPP_PROTO_CCP, CCP_RESET_REQ, p->rr_id);
}

/* An MPPE packet that could not be used. Stateful and out of step: one CCP
 * Reset-Request (RFC 3078 8.2), repeated a Restart period later only while
 * packets keep coming that cannot be decrypted. The peer's next FLUSHED
 * packet, or its next flag packet if it has no Reset-Request, brings us
 * back. No Reset-Ack is waited for. */
void mppe_rx_error(ppp_t *p)
{
    ppp_vj_rx_lost(&p->vj);
    p->cnt.comp_rx_errors++;
    if (ppp_mppe_rx_late(&p->mppe) >= PPP_MPPE_LATE_MAX) {
        /* the peer sends one count over and over: end the link rather than
         * stay up carrying nothing (a re-key would reuse the keystream) */
        p->tx_alg = p->rx_alg = PPP_COMP_NONE;
        request_close(p, PPP_END_MPPE_LOST);
        return;
    }
    if (!ppp_mppe_rx_out_of_step(&p->mppe))
        return;
    p->cnt.comp_rx_dropped++;
    ppp_vj_rx_lost(&p->vj);     /* a VJ packet may have been in it (RFC 1144 4.2) */
    if (p->rx_wait && p->rr_timer > 0)
        return;
    if (p->ccp.rejected_codes & (1u << CCP_RESET_REQ))
        return;
    if (!p->rx_wait)
        p->rr_id = ppp_fsm_new_id(&p->ccp);
    p->rx_wait = 1;
    p->rr_timer = p->cfg.comp_reset_ms ? p->cfg.comp_reset_ms : p->ccp.restart_ms;
    tx_cp_next(p, PPP_PROTO_CCP, CCP_RESET_REQ, p->rr_id);
}

/* Encryption required: MPPE must be up both ways within CCP's own retry
 * span (a request every restart_ms, max_configure of them, and one more for
 * slack) of the network phase starting. CCP that never converges, a peer
 * that never answers it, anything that leaves IPCP up with MPPE down: the
 * link ends instead of staying up carrying nothing. */
void encrypt_tick(ppp_t *p, uint32_t ms)
{
    uint32_t limit = p->cfg.restart_ms * (p->cfg.max_configure + 1u);

    if (!mppe_hold(p) || p->phase != PPP_PHASE_NETWORK || p->tx_alg == PPP_COMP_MPPE)
        return;
    p->enc_wait_ms += ms;
    if (p->enc_wait_ms >= limit)
        request_close(p, PPP_END_ENCRYPT_REQUIRED);
}

void ccp_tick(ppp_t *p, uint32_t ms)
{
    uint32_t rate = p->cfg.comp_rate ? p->cfg.comp_rate : PPP_COMP_RATE;

    if (p->ccp.state != PPP_FSM_OPENED)
        return;
    if (p->comp_credit < PPP_MAX_MRU) {
        p->comp_credit += (int32_t)(ms * rate);
        if (p->comp_credit > PPP_MAX_MRU)
            p->comp_credit = PPP_MAX_MRU;
    }
    if (!p->rx_wait)
        return;
    if (ms < p->rr_timer) {
        p->rr_timer -= ms;
        return;
    }
    p->rr_timer = 0;
    /* With MPPC nothing answers a Reset-Request but the next packet, which
     * carries FLUSHED (RFC 2118 4.3; the Reset-Ack is not used). A peer
     * with nothing to send is not a peer that did not hear us: there the
     * request is repeated only when a packet shows that it is needed
     * (comp_input). */
    if (p->rx_alg == PPP_COMP_DEFLATE)
        comp_reset_again(p);
}

static int ccp_ext_code(ppp_fsm_t *f, uint8_t code, uint8_t id,
                        const uint8_t *data, size_t len)
{
    ppp_t *p = (ppp_t *)f->ctx;

    (void)data; (void)len;
    switch (code) {
    case CCP_RESET_REQ:
        if (f->state != PPP_FSM_OPENED)
            return PPP_FSM_EXT_NONE;
        if (p->tx_alg == PPP_COMP_MPPE) {
            /* RFC 3078 8.2: the next packet resynchronises the peer
             * (stateful; stateless packets all do). What waits in the
             * buffer the peer would only drop. MPPE needs no Reset-Ack,
             * but the Linux kernel's receiver stays in its error state
             * until it sees one; Windows Code-Rejects it (which the FSM
             * notes), after which none is sent. */
            p->cnt.comp_tx_resets++;
            if (p->mppe.tx.stateful) {
                tx_purge_compressed(p);
                ppp_mppe_tx_resync(&p->mppe);
            }
            if (!(f->rejected_codes & (1u << CCP_RESET_ACK)))
                f->ops->send(f, CCP_RESET_ACK, id, NULL, 0, NULL, 0);
            return PPP_FSM_EXT_NONE;
        }
        /* RFC 1962 3.1: reset the compressor, and a Reset-Ack MUST go out
         * with the request's identifier, every time. */
        if (p->tx_alg == PPP_COMP_DEFLATE) {
            /* RFC 1979 section 2: history cleared, sequence number 0 */
            ppp_deflate_enc_reset(&p->cenc.d);
            p->tx_seq = 0;
        } else if (p->tx_alg == PPP_COMP_MPPC) {
            /* RFC 2118 4.3: history flushed, FLUSHED on the next packet;
             * the coherency count goes on */
            ppp_mppc_enc_flush(&p->cenc.m);
        }
        p->cnt.comp_tx_resets++;
        /* what is still waiting was compressed before the reset: the peer
         * could do nothing with it, and the Reset-Ack would wait behind it */
        tx_purge_compressed(p);
        f->ops->send(f, CCP_RESET_ACK, id, NULL, 0, NULL, 0);
        return PPP_FSM_EXT_NONE;
    case CCP_RESET_ACK:
        /* RFC 1962 3.1: for each Reset-Ack with the expected identifier.
         * MPPC does not use it: there the FLUSHED bit of a packet says
         * where the peer started afresh (RFC 2118 4.3). */
        if (f->state == PPP_FSM_OPENED && p->rx_wait && id == p->rr_id &&
            p->rx_alg == PPP_COMP_DEFLATE) {
            ppp_deflate_dec_reset(&p->cdec.d.s);
            p->rx_seq = 0;
            p->rx_wait = 0;
        }
        return PPP_FSM_EXT_NONE;
    default:
        return PPP_FSM_EXT_RUC;
    }
}

const ppp_fsm_ops_t ccp_ops = {
    fsm_send, ccp_reset, ccp_build_cr, ccp_recv_cr,
    NULL, ccp_recv_nak, ccp_recv_rej,
    ccp_up, ccp_down, NULL, NULL, ccp_ext_code
};

/* CCP from Initial: open it and send our request */
void ccp_start(ppp_t *p)
{
    p->ccp_wait_ms = 0;
    ppp_fsm_open(&p->ccp);
    ppp_fsm_up(&p->ccp);
}

/* While packets are encrypted: a copy of the Configure-Request that was
 * Acked, sent again before the Ack arrived. It gets the same Ack and changes
 * nothing: CCP is not negotiated again for it. */
int ccp_repeated(ppp_t *p, const uint8_t *info, size_t n)
{
    uint32_t v = mppe_agreed(p->cpend_mppe_key, p->cpend_mppe_h, p->cpend_mppc);

    if (p->tx_alg != PPP_COMP_MPPE || n < 10 || info[0] != PPP_CONF_REQ || info[1] != p->ccp.acked_id ||
        info[2] != 0 || info[3] != 10 || info[4] != CCP_OPT_MPPC || info[5] != 6 || get32(info + 6) != v)
        return 0;
    p->ccp.ops->send(&p->ccp, PPP_CONF_ACK, info[1], info + 4, 6, NULL, 0);
    return 1;
}

/* While CCP waits for the caller (encryption on request): what its first
 * request says about MPPE, before ours is built from it */
void ccp_prescan(ppp_t *p, const uint8_t *info, size_t n)
{
    size_t len, pos = 0, vlen;
    uint8_t type;
    const uint8_t *val;

    if (n < 4 || info[0] != PPP_CONF_REQ)
        return;
    len = (size_t)info[2] << 8 | info[3];
    if (len < 4 || len > n)
        return;
    while (ppp_fsm_next_option(info + 4, len - 4, &pos, &type, &val, &vlen)) {
        uint32_t v;
        if (type != CCP_OPT_MPPC || vlen != 4)
            continue;
        v = get32(val);
        if (!mppe_asks(p, v))
            continue;
        p->mppe_asked = 1;
        if (v & MPPC_BIT)
            p->mppc_asked = 1;
        mppe_settle(p, v, 1);
        p->cw_want_h = (uint8_t)((v & MPPE_BIT_H) != 0);
    }
}
