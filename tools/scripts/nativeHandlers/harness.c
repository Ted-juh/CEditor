/* harness.c — standalone host harness for a compiled native handler module (C++, C# NativeAOT, or Java
 * GraalVM native-image). Loads the module (argv[1], default ./ce_handlers_java.so) through the flat
 * ABI, provides a CeHostVtable, inits (which brings up the language runtime: GC for C#, isolate for
 * Java), checks hasHandler, and dispatches knob1.onValueChanged with a scalar payload of 10 —
 * asserting the handler ran and called back into the host (set("out", 21) + log("ran")). With a
 * "counter" script it also runs two instances of the module side by side, and with a second module
 * path (another panel's) both panels in one process. Used by verify-{java,csharp}.mjs when the
 * toolchain is available. */
#include "NativeHandlerAbi.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#ifdef _WIN32
 #define WIN32_LEAN_AND_MEAN
 #define PSAPI_VERSION 2      /* K32EnumProcessModules, in kernel32: nothing more to link */
 #include <windows.h>
 #include <psapi.h>
 static void* lib_open(const char* path) { return (void*)LoadLibraryA(path); }
 static void* lib_sym(void* lib, const char* name) { return (void*)GetProcAddress((HMODULE)lib, name); }
 static const char* lib_error(void) { static char text[32]; snprintf(text, sizeof text, "error %lu", (unsigned long)GetLastError()); return text; }
 #define DEFAULT_MODULE ".\\ce_handlers_java.dll"
#else
 #include <dlfcn.h>
 static void* lib_open(const char* path) { return dlopen(path, RTLD_NOW); }
 static void* lib_sym(void* lib, const char* name) { return dlsym(lib, name); }
 static const char* lib_error(void) { return dlerror(); }
 #define DEFAULT_MODULE "./ce_handlers_java.so"
#endif

static char g_out_key[64]; static double g_out_val; static char g_log[64];
/* knob2 — the calls that carry a value through the slots appended after ABI 1 */
static char g_logv_msg[64]; static double g_logv_val = -1; static int g_logv_tag = -1;
static int g_sx_list[16]; static int g_sx_list_n = -1; static char g_sx_hex[64]; static int g_sx_calls;
static int g_nrpn[3] = { -1, -1, -1 }; static double g_nrpn_val = -1;
static int g_cc_num = -1; static int g_cc_tag = -1; static int g_cc_b = -1;

static int  CE_CALL h_set(void* c, const CeStr* k, const CeValue* v, const CeValue* o) {
    (void)c;(void)o; size_t n = (size_t)k->len < sizeof(g_out_key)-1 ? (size_t)k->len : sizeof(g_out_key)-1;
    memcpy(g_out_key, k->ptr, n); g_out_key[n]=0;
    g_out_val = v->tag==CE_DOUBLE ? v->u.d : v->tag==CE_INT64 ? (double)v->u.i : 0; return 0;
}
static int  CE_CALL h_get(void* c, const CeStr* k, const CeStr* f, CeValue* out){
    (void)c;(void)f; if(!out) return 0; out->tag=CE_NULL;
    if (k && k->len == 12 && memcmp(k->ptr, "cutoff.value", 12) == 0) { out->tag=CE_DOUBLE; out->u.d=42.5; }
    return 0;
}
static void CE_CALL h_cc(void* c,int32_t a,int32_t b,const CeValue* v){ (void)c;(void)a; g_cc_num=b; g_cc_tag = v ? v->tag : -1; g_cc_b = (v && v->tag==CE_BOOL) ? v->u.b : -1; }
static double num(const CeValue* v){ return !v ? -1 : v->tag==CE_DOUBLE ? v->u.d : v->tag==CE_INT64 ? (double)v->u.i : -1; }
static void CE_CALL h_nrpn(void* c,int32_t a,int32_t b,int32_t d,const CeValue* v){ (void)c; g_nrpn[0]=a; g_nrpn[1]=b; g_nrpn[2]=d; g_nrpn_val=num(v); }
static void CE_CALL h_logv(void* c,int32_t lvl,const CeStr* m,const CeValue* v){
    (void)c;(void)lvl; size_t n=(size_t)m->len<sizeof(g_logv_msg)-1?(size_t)m->len:sizeof(g_logv_msg)-1;
    memcpy(g_logv_msg,m->ptr,n); g_logv_msg[n]=0; g_logv_tag = v ? v->tag : -1; g_logv_val = num(v);
}
static void CE_CALL h_sxv(void* c,const CeValue* v){
    (void)c; g_sx_calls++;
    if (v && v->tag==CE_LIST) { g_sx_list_n = (int)v->u.list.len; for (int i=0;i<g_sx_list_n && i<16;i++) g_sx_list[i]=(int)num(&v->u.list.items[i]); }
    else if (v && v->tag==CE_STRING) { size_t n=(size_t)v->u.s.len<sizeof(g_sx_hex)-1?(size_t)v->u.s.len:sizeof(g_sx_hex)-1; memcpy(g_sx_hex,v->u.s.ptr,n); g_sx_hex[n]=0; }
}
static void CE_CALL h_sx(void* c,const CeBytes* b){ (void)c;(void)b; }
static void CE_CALL h_log(void* c,int32_t lvl,const CeStr* m){ (void)c;(void)lvl; size_t n=(size_t)m->len<sizeof(g_log)-1?(size_t)m->len:sizeof(g_log)-1; memcpy(g_log,m->ptr,n); g_log[n]=0; }
static void CE_CALL h_emit(void* c,const CeStr* nm,const CeValue* d){ (void)c;(void)nm;(void)d; }
static void CE_CALL h_fv(void* c,CeValue* v){ (void)c;(void)v; }
static void* CE_CALL h_al(void* c,size_t n){ (void)c; return malloc(n); }
static void CE_CALL h_de(void* c,void* p,size_t n){ (void)c;(void)n; free(p); }

/* One plug-in instance's host, for the two-instance checks: what "count" was last set to there. */
typedef struct { double count; } Instance;
static int CE_CALL h_set_instance(void* c, const CeStr* k, const CeValue* v, const CeValue* o) {
    (void)o; Instance* in = (Instance*)c;
    if (k && k->len == 5 && memcmp(k->ptr, "count", 5) == 0) in->count = num(v);
    return 0;
}
typedef int  (CE_CALL *InitFn)(const CeHostVtable*, void**);
typedef int  (CE_CALL *DispFn)(void*, CeStr, CeStr, const CeValue*, CeValue*);
typedef int  (CE_CALL *HasFn)(void*, CeStr, CeStr);
typedef void (CE_CALL *ShutFn)(void*);

int main(int argc, char** argv) {
    void* lib = lib_open(argc>1?argv[1]:DEFAULT_MODULE);
    if (!lib) { printf("dlopen: %s\n", lib_error()); return 1; }
    uint32_t (CE_CALL *ver)(void)                                      = (uint32_t(CE_CALL*)(void))lib_sym(lib,"ce_handler_abi_version");
    int (CE_CALL *init)(const CeHostVtable*, void**)                   = (int(CE_CALL*)(const CeHostVtable*,void**))lib_sym(lib,"ce_handler_init");
    int (CE_CALL *disp)(void*, CeStr, CeStr, const CeValue*, CeValue*) = (int(CE_CALL*)(void*,CeStr,CeStr,const CeValue*,CeValue*))lib_sym(lib,"ce_handler_dispatch");
    int (CE_CALL *has)(void*, CeStr, CeStr)                            = (int(CE_CALL*)(void*,CeStr,CeStr))lib_sym(lib,"ce_handler_has");
    if (!ver||!init||!disp||!has) { printf("missing symbols\n"); return 1; }

    CeHostVtable vt; memset(&vt,0,sizeof(vt));
    vt.abi_version=CE_ABI_VERSION; vt.struct_size=sizeof(vt);
    vt.set=h_set; vt.get=h_get; vt.send_cc=h_cc; vt.send_nrpn=h_nrpn; vt.send_sysex=h_sx;
    vt.log=h_log; vt.emit=h_emit; vt.free_value=h_fv; vt.alloc=h_al; vt.dealloc=h_de;
    vt.log_value=h_logv; vt.send_sysex_value=h_sxv;

    void* st=NULL; int r=init(&vt,&st);
    CeStr sid = { "knob1", 5 }, ev = { "onValueChanged", 14 };
    int hh = has(st, sid, ev);
    CeValue p; memset(&p,0,sizeof(p)); p.tag=CE_DOUBLE; p.u.d=10;
    disp(st, sid, ev, &p, NULL);
    printf("abi=%u init=%d has=%d out(%s)=%.1f log='%s'\n", ver(), r, hh, g_out_key, g_out_val, g_log);
    int ok = ver()==1 && r==0 && hh==1 && g_out_val==21.0 && strcmp(g_log,"ran")==0;

    /* knob2, when the module has it: log("v", 1.5), sendSysex({F0,7F,F7}), sendSysex("F0 7E F7"),
     * sendNRPN(1, 2, 3, 400), sendCC(1, 64, true), and a read of cutoff.value (42.5) written back
     * as "typed" = 84.5. Each value must reach the host as the handler passed it — the bool as a bool. */
    CeStr sid2 = { "knob2", 5 };
    if (has(st, sid2, ev)) {
        disp(st, sid2, ev, &p, NULL);
        int core = strcmp(g_logv_msg,"v")==0 && g_logv_tag==CE_DOUBLE && g_logv_val==1.5
                && g_sx_calls==2 && g_sx_list_n==3 && g_sx_list[0]==0xF0 && g_sx_list[1]==0x7F && g_sx_list[2]==0xF7
                && strcmp(g_sx_hex,"F0 7E F7")==0
                && g_nrpn[0]==1 && g_nrpn[1]==2 && g_nrpn[2]==3 && g_nrpn_val==400
                && g_cc_num==64 && g_cc_tag==CE_BOOL && g_cc_b==1
                && strcmp(g_out_key,"typed")==0 && g_out_val==84.5;
        printf("knob2: log('%s', %g) sysex[%d]=%02X..%02X then '%s' nrpn(%d,%d,%d,%g) cc64=%s %s=%g -> %s\n", g_logv_msg, g_logv_val,
               g_sx_list_n, g_sx_list_n > 0 ? g_sx_list[0] : 0, g_sx_list_n > 0 ? g_sx_list[g_sx_list_n-1] : 0, g_sx_hex,
               g_nrpn[0], g_nrpn[1], g_nrpn[2], g_nrpn_val, g_cc_tag==CE_BOOL ? (g_cc_b ? "true" : "false") : "not a bool",
               g_out_key, g_out_val, core ? "ok" : "WRONG");
        ok = ok && core;
    }

    /* knob3, when the module has it (Java): eight calls with a null String, each of which must throw
     * NullPointerException in the handler rather than reach the host, then a log with a null value,
     * which is fine, and set("refused", 8). Before, the first of them crashed the JVM. */
    CeStr sid3 = { "knob3", 5 };
    if (has(st, sid3, ev)) {
        g_logv_msg[0] = 0; g_logv_tag = -1;
        int rc = disp(st, sid3, ev, &p, NULL);
        int nulls = rc == 0 && strcmp(g_out_key,"refused")==0 && g_out_val==8
                 && strcmp(g_logv_msg,"still running")==0 && g_logv_tag==CE_NULL;
        printf("knob3: dispatch=%d %s=%g last log '%s' -> %s\n", rc, g_out_key, g_out_val, g_logv_msg, nulls ? "ok" : "WRONG");
        ok = ok && nulls;
    }
    /* counter, when the module has it: two instances of one panel in one process. The handler counts
     * its calls in a field and sets "count". A is called twice and B once, then B is shut down and A is
     * called again: each host must see its own count, A 2, B 1, A 3. With the handler classes shared
     * between instances (the Java shim until October 2026), B saw 3 and A then 4. */
    CeStr sidc = { "counter", 7 };
    ShutFn shut = (ShutFn)lib_sym(lib, "ce_handler_shutdown");
    if (has(st, sidc, ev)) {
        Instance a = { -1 }, b = { -1 };
        CeHostVtable va = vt, vb = vt;
        va.set = h_set_instance; va.host_ctx = &a;
        vb.set = h_set_instance; vb.host_ctx = &b;
        void *sa = NULL, *sb = NULL;
        int ra = init(&va, &sa), rb = init(&vb, &sb);
        disp(sa, sidc, ev, &p, NULL); disp(sa, sidc, ev, &p, NULL);
        disp(sb, sidc, ev, &p, NULL);
        double a2 = a.count, b1 = b.count;
        if (shut) shut(sb);
        disp(sa, sidc, ev, &p, NULL);
        int apart = ra == 0 && rb == 0 && sa != sb && a2 == 2 && b1 == 1 && a.count == 3;
        printf("two instances: A counted %g, B %g, A after B closed %g -> %s\n", a2, b1, a.count, apart ? "ok" : "WRONG");
        ok = ok && apart;

        /* argv[2], when given: another panel's module (its own folder, the same class and script names,
         * a counter that adds 100), loaded into this process beside the first. Its instance must run its
         * own code, and the first panel's instance must not notice. The old Java shim found the first
         * panel's jar from the second panel's module and ran the first panel's counter. */
        if (argc > 2) {
            void* lib2 = lib_open(argv[2]);
            InitFn init2 = lib2 ? (InitFn)lib_sym(lib2, "ce_handler_init") : NULL;
            DispFn disp2 = lib2 ? (DispFn)lib_sym(lib2, "ce_handler_dispatch") : NULL;
            Instance c = { -1 };
            CeHostVtable vc = vt; vc.set = h_set_instance; vc.host_ctx = &c;
            void* sc = NULL;
            int rc2 = init2 ? init2(&vc, &sc) : -99;
            if (disp2 && rc2 == 0) disp2(sc, sidc, ev, &p, NULL);
            disp(sa, sidc, ev, &p, NULL);
            int panels = lib2 && rc2 == 0 && c.count == 100 && a.count == 4;
            printf("another panel: init=%d its counter %g, first panel's A %g -> %s\n", rc2, c.count, a.count, panels ? "ok" : "WRONG");
            ok = ok && panels;

            /* Both panels' runtimes busy side by side: 500 calls each, interleaved. The counters
             * throw and catch, fault on a null and collect garbage on every call (verify-*.mjs), so
             * each runtime's exception handling and GC run while the other's is loaded. */
            if (panels && disp2) {
                for (int i = 0; i < 500; i++) { disp(sa, sidc, ev, &p, NULL); disp2(sc, sidc, ev, &p, NULL); }
                int busy = a.count == 504 && c.count == 100.0 * 501;
                printf("both panels busy: A %g (504), other %g (50100) -> %s\n", a.count, c.count, busy ? "ok" : "WRONG");
                ok = ok && busy;
                /* How many runtime libraries the process has mapped: one JVM for Java (the second
                 * panel uses the first one's), one CoreCLR per panel for C#. */
                int nseen = 0;
#ifdef _WIN32
                HMODULE mods[1024]; DWORD bytes = 0;
                if (K32EnumProcessModules(GetCurrentProcess(), mods, sizeof mods, &bytes))
                    for (DWORD k = 0; k < bytes / sizeof(HMODULE) && k < 1024; k++) {
                        char name[MAX_PATH];
                        if (!K32GetModuleBaseNameA(GetCurrentProcess(), mods[k], name, sizeof name)) continue;
                        if (_stricmp(name, "coreclr.dll") == 0 || _stricmp(name, "jvm.dll") == 0) nseen++;
                    }
#else
                char line[4096], seen[8][1024];
                FILE* maps = fopen("/proc/self/maps", "r");
                while (maps && fgets(line, sizeof line, maps)) {
                    char* path = strchr(line, '/');
                    if (!path || (!strstr(path, "libcoreclr.") && !strstr(path, "libjvm."))) continue;
                    path[strcspn(path, "\n")] = 0;
                    int known = 0;
                    for (int k = 0; k < nseen; k++) if (strcmp(seen[k], path) == 0) known = 1;
                    if (!known && nseen < 8) { strncpy(seen[nseen], path, sizeof seen[0] - 1); seen[nseen][sizeof seen[0] - 1] = 0; nseen++; }
                }
                if (maps) fclose(maps);
#endif
                printf("runtime libraries mapped: %d\n", nseen);
            }
        }
        if (shut) shut(sa);
    }
    printf("%s\n", ok ? "NATIVE HANDLER E2E PASS" : "FAIL");
    return ok ? 0 : 1;
}
