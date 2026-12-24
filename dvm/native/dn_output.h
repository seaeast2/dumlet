#ifndef DUMLET_DN_OUTPUT_H
#define DUMLET_DN_OUTPUT_H
#include <inttypes.h>

static void dn_emit(dn_instance *c, const char *bytes, size_t size) {
    if (!size || dn_failed(c)) return;
    if (c->cfg.output) c->cfg.output(c->cfg.user,bytes,size);
#if DN_COMPAT
    else if (c == dn_default && fwrite(bytes,1,size,stdout) != size)
        dn_fail(c,DN_OUTPUT,"stdout write failed");
#endif
}

/* Validate everything before the first callback. Only trusted constant
 * formats reach snprintf. Unused trailing arguments have already run. */
static uint32_t dn_print(dn_instance *c, const char *kinds, const uint32_t *args) {
    const char *fmt = dn_text(&c->mem,args[0]);
    if (dn_failed(c)) return 0;
    size_t n = 1;
    for (const char *p = fmt; *p; ++p) {
        if (*p != '%') continue;
        ++p;
        if (*p == '%') continue;
        if (!*p || !strchr("dcfs",*p) || kinds[n] != ((*p == 'c' || *p == 'd') ? 'i' : *p))
            return dn_fail(c,DN_OUTPUT,"invalid printf format or arguments");
        if (*p == 's') dn_text(&c->mem,args[n]);
        if (dn_failed(c)) return 0;
        ++n;
    }
#if DN_COMPAT
    if (c == dn_default && !strcmp(fmt,"%d")) { dumlet_output((int32_t)args[1]); return 0; }
#endif
    n = 1;
    for (const char *p = fmt; *p && !dn_failed(c); ) {
        if (*p != '%') {
            size_t len = strcspn(p,"%");
            dn_emit(c,p,len);
            p += len;
            continue;
        }
        char spec = p[1];
        p += 2;
        if (spec == '%') { dn_emit(c,"%%",2); continue; }
        uint32_t x = args[n++];
        if (spec == 's') {
            const char *s = dn_text(&c->mem,x);
            dn_emit(c,s,strlen(s));
        } else {
            char buf[64];
            int len;
            if (spec == 'f') len = snprintf(buf,sizeof buf,"%f",(double)dn_float(x));
            else if (spec == 'd') len = snprintf(buf,sizeof buf,"%" PRId32,(int32_t)x);
            else { buf[0] = (char)x; len = 1; }
            if (len < 0 || (size_t)len >= sizeof buf) return dn_fail(c,DN_OUTPUT,"output formatting failed");
            dn_emit(c,buf,(size_t)len);
        }
    }
    return 0;
}
#endif
