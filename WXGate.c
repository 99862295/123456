// WXGate.c — 纯 C 实现的运行时门闸压制（不依赖 Theos / iOS SDK）
// 目标：注入 WeChat 后拦截验证弹窗、强制授权状态、授权页走本地成功。
// 只使用 objc runtime 的公开 API，通过 dynamic_lookup 解析。

typedef signed char BOOL;
typedef struct objc_class *Class;
typedef struct objc_object *id;
typedef struct objc_selector *SEL;
typedef struct objc_method *Method;
typedef struct objc_ivar *Ivar;

extern id objc_getClass(const char *name);
extern SEL sel_registerName(const char *name);
extern Method class_getInstanceMethod(Class cls, SEL name);
extern void *method_getImplementation(Method m);
extern void *method_setImplementation(Method m, void *imp);
extern Ivar *class_copyIvarList(Class cls, unsigned int *outCount);
extern const char *ivar_getName(Ivar ivar);
extern Class *objc_copyClassList(unsigned int *outCount);
extern const char *object_getClassName(id obj);
extern void free(void *);
extern void *objc_msgSend(void *self, SEL op, ...);
extern char *strstr(const char *haystack, const char *needle);
extern int strcmp(const char *a, const char *b);

static inline id msg0(id o, SEL s) {
    return ((id (*)(id, SEL))objc_msgSend)(o, s);
}
static inline const char *utf8(id s) {
    if (!s) return 0;
    return ((const char *(*)(id, SEL))objc_msgSend)(s, sel_registerName("UTF8String"));
}

static int has(const char *hay, const char *needle) {
    if (!hay || !needle) return 0;
    return strstr(hay, needle) != 0;
}

// UTF-8 关键词
static const char *K_VERIFY   = "\xe9\xaa\x8c\xe8\xaf\x81";          // 验证
static const char *K_AUTH     = "\xe6\x8e\x88\xe6\x9d\x83";          // 授权
static const char *K_ACTIVATE = "\xe6\xbf\x80\xe6\xb4\xbb";          // 激活
static const char *K_APP      = "\xe5\xbe\xae\xe5\xba\x94\xe7\x94\xa8"; // 微应用
static const char *K_INVITE   = "\xe9\x82\x80\xe8\xaf\xb7\xe7\xa0\x81"; // 邀请码

static int looks_verify(const char *s) {
    return has(s, K_VERIFY) || has(s, K_AUTH) || has(s, K_ACTIVATE) || has(s, K_APP) || has(s, K_INVITE);
}

static int is_verify_alert(id vc) {
    if (!vc) return 0;
    const char *cn = object_getClassName(vc);
    if (!cn || !strstr(cn, "UIAlertController")) return 0;
    const char *t = utf8(msg0(vc, sel_registerName("title")));
    const char *m = utf8(msg0(vc, sel_registerName("message")));
    return looks_verify(t) || looks_verify(m);
}

static int inited = 0;
static int model_done = 0;
static int page_done = 0;
static int present_done = 0;

// ---------- present 拦截 ----------
static void (*orig_present)(id, SEL, id, BOOL, id);
static void wx_init(void);

static void wx_present(id self, SEL _cmd, id vc, BOOL animated, id completion) {
    wx_init();
    if (is_verify_alert(vc)) {
        if (completion) ((void (*)(void *))completion)(completion);
        return;
    }
    orig_present(self, _cmd, vc, animated, completion);
}

// ---------- 授权页本地成功 ----------
static SEL sel_complete;
static Class g_auth_page;

static void (*orig_vdl)(id, SEL);
static void wx_vdl(id self, SEL _cmd) {
    orig_vdl(self, _cmd);
    ((void (*)(id, SEL))objc_msgSend)(self, sel_complete);
}

static void (*orig_vda)(id, SEL, BOOL);
static void wx_vda(id self, SEL _cmd, BOOL animated) {
    orig_vda(self, _cmd, animated);
    if (g_auth_page) {
        BOOL isPage = ((BOOL (*)(id, SEL, Class))objc_msgSend)(self, sel_registerName("isKindOfClass:"), g_auth_page);
        if (isPage) ((void (*)(id, SEL))objc_msgSend)(self, sel_complete);
    }
}

// ---------- 授权模型 activated ----------
static BOOL wx_activated(id self, SEL _cmd) { (void)self; (void)_cmd; return 1; }

static Class find_model(void) {
    unsigned int n = 0;
    Class *all = objc_copyClassList(&n);
    Class hit = 0;
    for (unsigned int i = 0; i < n; i++) {
        Class c = all[i];
        unsigned int m = 0;
        Ivar *ivs = class_copyIvarList(c, &m);
        int a = 0, e = 0;
        for (unsigned int k = 0; k < m; k++) {
            const char *nm = ivar_getName(ivs[k]);
            if (!nm) continue;
            if (strcmp(nm, "_activated") == 0) a = 1;
            if (strcmp(nm, "_endTime") == 0) e = 1;
        }
        free(ivs);
        if (a && e) { hit = c; break; }
    }
    free(all);
    return hit;
}

static void patch_model(void) {
    if (model_done) return;
    Class c = find_model();
    if (!c) return;
    Method m = class_getInstanceMethod(c, sel_registerName("activated"));
    if (m) { method_setImplementation(m, (void *)wx_activated); model_done = 1; }
}

static void patch_auth_page(void) {
    if (page_done) return;
    unsigned int n = 0;
    Class *all = objc_copyClassList(&n);
    Class page = 0;
    for (unsigned int i = 0; i < n; i++) {
        if (class_getInstanceMethod(all[i], sel_registerName("completeOfflineAuthorizationSuccess"))) {
            page = all[i];
            break;
        }
    }
    free(all);
    if (!page) return;
    g_auth_page = page;
    sel_complete = sel_registerName("completeOfflineAuthorizationSuccess");
    Method vdl = class_getInstanceMethod(page, sel_registerName("viewDidLoad"));
    if (vdl) {
        orig_vdl = (void *)method_getImplementation(vdl);
        method_setImplementation(vdl, (void *)wx_vdl);
        page_done = 1;
    }
}

static void install_present(void) {
    if (present_done) return;
    Class vc = objc_getClass("UIViewController");
    if (!vc) return;
    Method m = class_getInstanceMethod(vc, sel_registerName("presentViewController:animated:completion:"));
    if (m) {
        orig_present = (void *)method_getImplementation(m);
        method_setImplementation(m, (void *)wx_present);
    }
    Method vda = class_getInstanceMethod(vc, sel_registerName("viewDidAppear:"));
    if (vda) {
        orig_vda = (void *)method_getImplementation(vda);
        method_setImplementation(vda, (void *)wx_vda);
    }
    present_done = 1;
}

static void wx_init(void) {
    if (!inited) inited = 1;
    patch_model();
    patch_auth_page();
    install_present();
}

__attribute__((constructor)) static void wx_ctor(void) {
    wx_init();
}