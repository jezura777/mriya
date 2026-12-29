#define _POSIX_C_SOURCE 200809L
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/cursorfont.h>
#include <X11/keysym.h>
#include <X11/XKBlib.h>
#include <X11/XF86keysym.h>
#include <X11/extensions/Xrandr.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include <errno.h>
#include <stdarg.h>

typedef enum { STATE_NORMAL, STATE_FLOATING, STATE_MAXIMIZED, STATE_FULLSCREEN } ClientState;

#define MAX_CLIENTS 256
#define MAX_WORKSPACES 10
#define SCROLL_STEP 300
#define TITLE_HEIGHT 20
#define BUTTON_SIZE 12
#define BUTTON_MARGIN 2

typedef struct Client {
    Window window;
    Window frame;
    int x, y;
    unsigned int width, height;
    int orig_x, orig_y;
    unsigned int orig_width, orig_height;
    ClientState state;
    ClientState prev_state;
    int workspace;
    struct Monitor *monitor;
    int mapped;
    int urgent;
    int ispanel;
    struct Client *next;
    struct Client *prev;
    struct Client *next_stack;
    struct Client *prev_stack;
    int border_width;
    int orig_border_width;
    int basew, baseh;
    char title[256];
} Client;

typedef struct Monitor {
    int x, y;
    unsigned int width, height;
    int num;
    int bh;
    int bbh;
    int primary;
    struct Monitor *next;
    struct Monitor *prev;
} Monitor;

typedef struct {
    unsigned int mod;
    KeySym keysym;
    void (*func)(const char *arg);
    const char *arg;
} Key;

typedef struct {
    unsigned int mod;
    unsigned int button;
    void (*func)(const char *arg);
    const char *arg;
} Button;

typedef struct {
    const char *symbol;
    void (*arrange)(Monitor *);
} Layout;

typedef struct {
    const char *class;
    const char *instance;
    const char *title;
    unsigned int tags;
    int isfloating;
    int monitor;
} Rule;

static void tile(Monitor *m);
static void monocle(Monitor *m);

#include "config.h"

#define LENGTH(X) (sizeof X / sizeof X[0])
#define BUTTONMASK (ButtonPressMask|ButtonReleaseMask)
#define CLEANMASK(mask) (mask & ~(numlockmask|LockMask) & (ShiftMask|ControlMask|Mod1Mask|Mod2Mask|Mod3Mask|Mod4Mask|Mod5Mask))
#define ISVISIBLE(C) (C->workspace == workspace)
#define ISVISIBLE_MON(m, C) ((C)->workspace == workspace)

static Display *dpy;
static int screen;
static Window root;
static int sw, sh;
static Monitor *mons = NULL;
static Monitor *selmon = NULL;
static Client *ws_clients[MAX_WORKSPACES];
static Client *ws_stack[MAX_WORKSPACES];
static Client *sel;
static int scroll_x;
static int workspace;
static Client *lastsel[MAX_WORKSPACES];
static int running = 1;
static int restart = 0;
static volatile sig_atomic_t need_rekey = 0;
static Cursor cursor_normal;
static Cursor cursor_move;
static Cursor cursor_resize;
static int inner_gaps = INNER_GAP;
static int outer_gaps = OUTER_GAP;
static unsigned int numlockmask = 0;

static unsigned long col_norm_bg;
static unsigned long col_norm_outer_border;
static unsigned long col_norm_inner_border;
static unsigned long col_sel_bg;
static unsigned long col_sel_outer_border;
static unsigned long col_sel_inner_border;
static unsigned long col_urgent;
static unsigned long col_title_active_bg;
static unsigned long col_title_active_fg;
static unsigned long col_title_inactive_bg;
static unsigned long col_title_inactive_fg;
static unsigned long col_move_indicator;
static Window indicator_win = None;
static GC gc;
static XFontStruct *font;

enum { WMProtocols, WMDelete, WMState, WMTakeFocus };
static Atom wmatom[4];

enum {
    NetWMWindowType, NetWMWindowTypeDock, NetWMWindowTypeDialog,
    NetWMWindowTypeToolbar, NetWMWindowTypeMenu, NetWMWindowTypeSplash,
    NetWMWindowTypeUtility, NetWMWindowTypeNotification,
    NetWMState, NetWMStateFullScreen,
    NetWMStrutPartial, NetWMStrut,
    NetActiveWindow,
    NetNumberOfDesktops, NetDesktopNames, NetCurrentDesktop, NetWMDesktop,
    NetLast
};
static Atom netatom[NetLast];
static Atom net_supporting_wm_check;
static Window wmcheckwin;

static int (*xerrorxlib)(Display *, XErrorEvent *);

static void autostart(void);
static void checkotherwm(void);
static void cleanup(void);
static void clientmessage(XEvent *e);
static void configurenotify(XEvent *e);
static void configurerequest(XEvent *e);
static Monitor *createmon(int num, int x, int y, int w, int h);
static void destroynotify(XEvent *e);
static void die(const char *fmt, ...);
static void drawbar(Monitor *m);
static void drawtitle(Client *c);
static void enternotify(XEvent *e);
static void expose(XEvent *e);
static void focus(Client *c);
static void unfocus(Client *c, int setfocus);
static void focusin(XEvent *e);
static void focusmon(const char *arg);
static void ensure_visible(Client *c);

static void focusleft(const char *arg);
static void focusright(const char *arg);
static Atom getatomprop(Client *c, Atom prop);
static int getrootptr(int *x, int *y);
static long getstate(Window w);
static int gettextprop(Window w, Atom atom, char *text, unsigned int size);
static void grabbuttons(Client *c, int focused);
static void grabkeys(void);
static void initatoms(void);
static void initcolors(void);
static void buttonpress(XEvent *e);
static void keypress(XEvent *e);
static void killclient(const char *arg);
static void manage(Window w, XWindowAttributes *wa);
static void mappingnotify(XEvent *e);
static void maprequest(XEvent *e);
static void motionnotify(XEvent *e);
static void movemouse(const char *arg);
static void propertynotify(XEvent *e);
static void quit(const char *arg);
static void resize(Client *c, int x, int y, int w, int h, int interact);
static void configure(Client *c);
static void resizemouse(const char *arg);
static void restack(void);
static void restartwm(const char *arg);
static void run(void);
static void scan(void);
static int ignorewindow(Window w);
static int sendevent(Client *c, Atom proto);
static void sendmon(Client *c, Monitor *m);
static void setclientstate(Client *c, long state);
static void setfocus(Client *c);
static void setfullscreen(Client *c, int fullscreen);
static void setup(void);
static void showhide(void);
static void sigchld(int unused);
static void spawn(const char *arg);
static void tag(const char *arg);
static void tagmon(const char *arg);
static void togglefloating(const char *arg);
static void togglemaximize(const char *arg);
static void togglefullscreen(const char *arg);
static void toggletag(const char *arg);
static void toggleview(const char *arg);
static void unmanage(Client *c, int destroyed);
static void unmapnotify(XEvent *e);
static void updateclientlist(void);
static int updategeom(void);
static void updatenumlockmask(void);
static void updatesizehints(Client *c);
static void updatestatus(void);
static void updatetitle(Client *c);
static void updatewindowtype(Client *c);
static void updatewmhints(Client *c);
static void updateworkspaces(void);
static int workspace_has_clients(int ws);
static void view(const char *arg);
static Client *wintoclient(Window w);
static Client *frametoclient(Window w);
static Monitor *wintomon(Window w);
static Monitor *pointtomon(int x, int y);
static int xerror(Display *dpy, XErrorEvent *ee);
static int xerrordummy(Display *dpy, XErrorEvent *ee);
static int xerrorstart(Display *dpy, XErrorEvent *ee);
static void zoom(const char *arg);
static void scrollleft(const char *arg);
static void scrollright(const char *arg);
static void setgaps(const char *arg);
static void ws_up(const char *arg);
static void ws_down(const char *arg);
static void arrange(void);
static int get_total_strip_width(void);
static Monitor *first_mon(void);
static Monitor *leftmost_mon(void);
static Monitor *monitor_at(int x);
static int display_span(void);
static void clamp_scroll(void);
static int is_tiled(Client *c);
static void move_client_workspace(Client *c, int ws);
static int is_tiled_in(Client *c);
static void attach(Client *c);
static void attachstack(Client *c);

static void (*handler[LASTEvent])(XEvent *) = {
    [ClientMessage] = clientmessage,
    [ConfigureNotify] = configurenotify,
    [ConfigureRequest] = configurerequest,
    [DestroyNotify] = destroynotify,
    [EnterNotify] = enternotify,
    [Expose] = expose,
    [FocusIn] = focusin,
    [KeyPress] = keypress,
    [MappingNotify] = mappingnotify,
    [MapRequest] = maprequest,
    [MotionNotify] = motionnotify,
    [PropertyNotify] = propertynotify,
    [ButtonPress] = buttonpress,
    [UnmapNotify] = unmapnotify
};

static void die(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    if (fmt[0] && fmt[strlen(fmt)-1] == ':') {
        fputc(' ', stderr);
        perror(NULL);
    } else {
        fputc('\n', stderr);
    }
    exit(1);
}

static int gettextprop(Window w, Atom atom, char *text, unsigned int size) {
    char **list = NULL;
    int n;
    XTextProperty name;
    if (!text || size == 0) return 0;
    text[0] = '\0';
    if (!XGetTextProperty(dpy, w, &name, atom) || !name.nitems) return 0;
    if (name.encoding == XA_STRING)
        strncpy(text, (char *)name.value, size - 1);
    else {
        if (XmbTextPropertyToTextList(dpy, &name, &list, &n) >= Success && n > 0 && *list) {
            strncpy(text, *list, size - 1);
            XFreeStringList(list);
        }
    }
    text[size - 1] = '\0';
    XFree(name.value);
    return 1;
}

static void sigchld(int unused) {
    if (signal(SIGCHLD, sigchld) == SIG_ERR)
        die("can't install SIGCHLD handler:");
    while (0 < waitpid(-1, NULL, WNOHANG));
}

static Monitor *first_mon(void) {
    Monitor *m;
    for (m = mons; m; m = m->next) if (m->primary) return m;
    return mons;
}

static Monitor *leftmost_mon(void) {
    Monitor *m, *best = NULL;
    for (m = mons; m; m = m->next)
        if (!best || m->x < best->x || (m->x == best->x && m->y < best->y)) best = m;
    return best;
}

static Monitor *monitor_at(int x) {
    Monitor *m, *last = NULL;
    for (m = mons; m; m = m->next) {
        last = m;
        if (x >= m->x && x < m->x + (int)m->width) return m;
    }
    return last;
}

static int display_span(void) {
    Monitor *m;
    int min_x = 0, max_right = 0, first = 1;
    for (m = mons; m; m = m->next) {
        if (first || m->x < min_x) min_x = m->x;
        if (first || m->x + (int)m->width > max_right) max_right = m->x + (int)m->width;
        first = 0;
    }
    return max_right - min_x;
}

static void sigrekey(int sig) {
    need_rekey = 1;
}

static void autostart(void) {
    int i;
    for (i = 0; i < AUTOSTART_LEN; i++) {
        if (fork() == 0) {
            setsid();
            execlp("/bin/sh", "sh", "-c", autostart_cmds[i], NULL);
            _exit(1);
        }
    }
}

static Monitor *createmon(int num, int x, int y, int w, int h) {
    Monitor *m = calloc(1, sizeof(Monitor));
    if (!m) die("calloc:");
    m->num = num;
    m->x = x;
    m->y = y;
    m->width = w;
    m->height = h;
    m->bh = 0;
    m->bbh = 0;
    m->primary = 0;
    m->next = NULL;
    m->prev = NULL;
    return m;
}

#define MAX_MONITORS 32
typedef struct { int x, y; unsigned int width, height; int primary; } Geom;

static int query_monitors(Geom *geoms, int max) {
    XRRMonitorInfo *infos;
    int n = 0, i, count = 0;
    infos = XRRGetMonitors(dpy, root, True, &n);
    if (infos && n > 0) {
        for (i = 0; i < n && count < max; i++) {
            int j;
            if (infos[i].width == 0 || infos[i].height == 0) continue;
            for (j = 0; j < count; j++)
                if (geoms[j].x == infos[i].x && geoms[j].y == infos[i].y &&
                    geoms[j].width == infos[i].width && geoms[j].height == infos[i].height) break;
            if (j < count) continue;
            geoms[count++] = (Geom){ infos[i].x, infos[i].y, infos[i].width, infos[i].height, infos[i].primary };
        }
    }
    if (infos) XFree(infos);
    if (count == 0 && sw > 0 && sh > 0) {
        geoms[0] = (Geom){ 0, 0, (unsigned int)sw, (unsigned int)sh, 1 };
        count = 1;
    }
    return count;
}

static int updategeom(void) {
    Geom geoms[MAX_MONITORS];
    Monitor *old[MAX_MONITORS];
    int n_old = 0, n_new, i, dirty = 0;
    Monitor *m;
    Client *c;
    if (sw <= 0 || sh <= 0) return 0;
    n_new = query_monitors(geoms, MAX_MONITORS);
    if (n_new <= 0) return 0;
    for (m = mons; m && n_old < MAX_MONITORS; m = m->next) old[n_old++] = m;
    for (i = 0; i < n_new; i++) {
        if (i < n_old) {
            if (old[i]->x != geoms[i].x || old[i]->y != geoms[i].y ||
                old[i]->width != geoms[i].width || old[i]->height != geoms[i].height) {
                old[i]->x = geoms[i].x; old[i]->y = geoms[i].y;
                old[i]->width = geoms[i].width; old[i]->height = geoms[i].height;
                old[i]->primary = geoms[i].primary;
                dirty = 1;
            }
        } else {
            old[i] = createmon(i, geoms[i].x, geoms[i].y, geoms[i].width, geoms[i].height);
            dirty = 1;
        }
    }
    for (i = n_new; i < n_old; i++) {
        int w;
        for (w = 0; w < MAX_WORKSPACES; w++)
            for (c = ws_clients[w]; c; c = c->next)
                if (c->monitor == old[i]) c->monitor = old[0];
        if (selmon == old[i]) selmon = old[0];
        free(old[i]);
        dirty = 1;
    }
    mons = old[0];
    for (i = 0; i < n_new; i++) {
        old[i]->num = i;
        old[i]->prev = i > 0 ? old[i-1] : NULL;
        old[i]->next = i + 1 < n_new ? old[i+1] : NULL;
    }
    { int found = 0; for (i = 0; i < n_new; i++) if (selmon == old[i]) found = 1; if (!found) selmon = mons; }
    return dirty;
}

static Client *wintoclient(Window w) {
    Client *c;
    int w_;
    for (w_ = 0; w_ < MAX_WORKSPACES; w_++)
        for (c = ws_clients[w_]; c; c = c->next)
            if (c->window == w) return c;
    return NULL;
}

static Client *frametoclient(Window w) {
    Client *c;
    int w_;
    for (w_ = 0; w_ < MAX_WORKSPACES; w_++)
        for (c = ws_clients[w_]; c; c = c->next)
            if (c->frame == w) return c;
    return NULL;
}

static Monitor *pointtomon(int x, int y) {
    Monitor *m, *best = NULL;
    long bestd = 0;
    for (m = mons; m; m = m->next) {
        long dx, dy;
        if (x >= m->x && x < m->x + (int)m->width && y >= m->y && y < m->y + (int)m->height)
            return m;
        dx = x - (m->x + (int)m->width / 2);
        dy = y - (m->y + (int)m->height / 2);
        if (!best || dx*dx + dy*dy < bestd) { best = m; bestd = dx*dx + dy*dy; }
    }
    return best;
}

static Monitor *wintomon(Window w) {
    int x, y;
    Client *c;
    if (w == root && getrootptr(&x, &y)) return pointtomon(x, y);
    if ((c = wintoclient(w))) return c->monitor ? c->monitor : selmon;
    return selmon;
}

static int getrootptr(int *x, int *y) {
    int di;
    unsigned int dui;
    Window dummy;
    return XQueryPointer(dpy, root, &dummy, &dummy, x, y, &di, &di, &dui);
}

static void updatesizehints(Client *c) {
    long msize;
    XSizeHints size;
    if (!XGetWMNormalHints(dpy, c->window, &size, &msize))
        size.flags = PSize;
    if (size.flags & PBaseSize) {
        c->basew = size.base_width;
        c->baseh = size.base_height;
    } else if (size.flags & PMinSize) {
        c->basew = size.min_width;
        c->baseh = size.min_height;
    } else
        c->basew = c->baseh = 0;
}

static void updatetitle(Client *c) {
    if (!gettextprop(c->window, XA_WM_NAME, c->title, sizeof(c->title)))
        c->title[0] = '\0';
    if (c->frame) drawtitle(c);
}

static void updatewindowtype(Client *c) {
    Atom wtype = getatomprop(c, netatom[NetWMWindowType]);
    if (wtype == netatom[NetWMWindowTypeDock] ||
        wtype == netatom[NetWMWindowTypeToolbar] ||
        wtype == netatom[NetWMWindowTypeMenu] ||
        wtype == netatom[NetWMWindowTypeSplash] ||
        wtype == netatom[NetWMWindowTypeNotification] ||
        wtype == netatom[NetWMWindowTypeUtility]) {
        c->state = STATE_FLOATING;
        c->border_width = 0;
        c->ispanel = 1;
    } else if (wtype == netatom[NetWMWindowTypeDialog]) {
        c->state = STATE_FLOATING;
    }
    Atom state = getatomprop(c, netatom[NetWMState]);
    if (state == netatom[NetWMStateFullScreen])
        setfullscreen(c, 1);
}

static void updatewmhints(Client *c) {
    XWMHints *wmh;
    if ((wmh = XGetWMHints(dpy, c->window))) {
        if (c == sel && wmh->flags & XUrgencyHint) {
            wmh->flags &= ~XUrgencyHint;
            XSetWMHints(dpy, c->window, wmh);
        } else
            c->urgent = (wmh->flags & XUrgencyHint) ? 1 : 0;
        XFree(wmh);
    }
}

static Atom getatomprop(Client *c, Atom prop) {
    int di;
    unsigned long dl;
    unsigned char *p = NULL;
    Atom da, atom = None;
    if (XGetWindowProperty(dpy, c->window, prop, 0L, sizeof(atom), False, XA_ATOM,
        &da, &di, &dl, &dl, &p) == Success && p) {
        atom = *(Atom *)p;
        XFree(p);
    }
    return atom;
}

static long getdesktop(Window w) {
    int di;
    unsigned long dl, n;
    unsigned char *p = NULL;
    Atom da;
    if (XGetWindowProperty(dpy, w, netatom[NetWMDesktop], 0L, 1L, False, XA_CARDINAL,
        &da, &di, &n, &dl, &p) != Success || !p) return -1;
    if (n == 0) { XFree(p); return -1; }
    long result = *(long *)p;
    XFree(p);
    return result;
}

static long getstate(Window w) {
    int format;
    long result = -1;
    unsigned char *p = NULL;
    unsigned long n, extra;
    Atom real;
    if (XGetWindowProperty(dpy, w, wmatom[WMState], 0L, 2L, False, wmatom[WMState],
        &real, &format, &n, &extra, (unsigned char **)&p) != Success)
        return -1;
    if (n != 0) result = *p;
    XFree(p);
    return result;
}

static void setclientstate(Client *c, long state) {
    long data[] = { state, None };
    XChangeProperty(dpy, c->window, wmatom[WMState], wmatom[WMState], 32,
        PropModeReplace, (unsigned char *)data, 2);
}

static int sendevent(Client *c, Atom proto) {
    int n;
    Atom *protocols;
    int exists = 0;
    XEvent ev;
    if (XGetWMProtocols(dpy, c->window, &protocols, &n)) {
        while (!exists && n--)
            exists = protocols[n] == proto;
        XFree(protocols);
    }
    if (exists) {
        ev.type = ClientMessage;
        ev.xclient.window = c->window;
        ev.xclient.message_type = wmatom[WMProtocols];
        ev.xclient.format = 32;
        ev.xclient.data.l[0] = proto;
        ev.xclient.data.l[1] = CurrentTime;
        XSendEvent(dpy, c->window, False, NoEventMask, &ev);
    }
    return exists;
}

static void setfocus(Client *c) {
    XSetInputFocus(dpy, c->window, RevertToPointerRoot, CurrentTime);
    XChangeProperty(dpy, root, XInternAtom(dpy, "_NET_ACTIVE_WINDOW", False),
        XA_WINDOW, 32, PropModeReplace, (unsigned char *)&(c->window), 1);
    sendevent(c, wmatom[WMTakeFocus]);
}

static void focus(Client *c) {
    Client *old = sel;
    if (!c || !ISVISIBLE(c))
        for (c = ws_stack[workspace]; c && !ISVISIBLE(c); c = c->next_stack);
    if (sel && sel != c) unfocus(sel, 0);
    if (c) {
        selmon = monitor_at(c->x);
        if (c->state == STATE_FLOATING) {
            if (c->frame) XRaiseWindow(dpy, c->frame); else XRaiseWindow(dpy, c->window);
        }
        sel = c;
        lastsel[workspace] = c;
        setfocus(c);
        XUngrabKeyboard(dpy, CurrentTime);
        if (!c->frame) XSetWindowBorder(dpy, c->window, col_sel_outer_border);
        drawtitle(c);
        if (old && old != c) {
            if (!old->frame) XSetWindowBorder(dpy, old->window, col_norm_outer_border);
            drawtitle(old);
        }
        drawbar(selmon);
    } else {
        sel = NULL;
        XSetInputFocus(dpy, root, RevertToPointerRoot, CurrentTime);
        XUngrabKeyboard(dpy, CurrentTime);
        XDeleteProperty(dpy, root, XInternAtom(dpy, "_NET_ACTIVE_WINDOW", False));
    }
}

static void unfocus(Client *c, int setfocus) {
    if (!c) return;
    grabbuttons(c, 0);
    if (!c->frame) XSetWindowBorder(dpy, c->window, col_norm_outer_border);
    drawtitle(c);
    if (setfocus) {
        XSetInputFocus(dpy, root, RevertToPointerRoot, CurrentTime);
        XDeleteProperty(dpy, root, XInternAtom(dpy, "_NET_ACTIVE_WINDOW", False));
    }
}

static void grabbuttons(Client *c, int focused) {
    unsigned int i, j;
    unsigned int modifiers[] = { 0, LockMask, numlockmask, numlockmask|LockMask };
    XUngrabButton(dpy, AnyButton, AnyModifier, c->window);
    if (!focused) return;
    for (i = 0; i < LENGTH(buttons); i++)
        for (j = 0; j < LENGTH(modifiers); j++)
            XGrabButton(dpy, buttons[i].button,
                buttons[i].mod | modifiers[j],
                c->window, False, BUTTONMASK,
                GrabModeAsync, GrabModeAsync, None, None);
}

static void updatenumlockmask(void) {
    unsigned int i, j;
    XModifierKeymap *modmap;
    numlockmask = 0;
    modmap = XGetModifierMapping(dpy);
    for (i = 0; i < 8; i++)
        for (j = 0; j < modmap->max_keypermod; j++)
            if (modmap->modifiermap[i * modmap->max_keypermod + j]
                == XKeysymToKeycode(dpy, XK_Num_Lock))
                numlockmask = (1 << i);
    XFreeModifiermap(modmap);
}

static void grabkeys(void) {
    unsigned int i, j;
    unsigned int modifiers[] = { 0, LockMask, numlockmask, numlockmask|LockMask };
    KeyCode code;
    int valid = 0;
    for (i = 0; i < LENGTH(keys); i++)
        if (XKeysymToKeycode(dpy, keys[i].keysym)) { valid = 1; break; }
    if (!valid) return;
    XUngrabKey(dpy, AnyKey, AnyModifier, root);
    for (i = 0; i < LENGTH(keys); i++)
        if ((code = XKeysymToKeycode(dpy, keys[i].keysym)))
            for (j = 0; j < LENGTH(modifiers); j++)
                XGrabKey(dpy, code, keys[i].mod | modifiers[j], root,
                    True, GrabModeAsync, GrabModeAsync);
}

static int col_w_of(void) {
    int usable = first_mon()->width - 2 * outer_gaps;
    int cw = (usable - inner_gaps) / 2;
    if (cw < 200) cw = 200;
    return cw;
}

static int is_tiled_in(Client *c) {
    return c && c->state != STATE_FLOATING && c->state != STATE_FULLSCREEN && !c->ispanel;
}

static int is_tiled(Client *c) { return is_tiled_in(c); }

static void clamp_scroll(void) {
    int total = get_total_strip_width();
    int span = display_span();
    if (total < span) {
#if STRIP_ALIGN == 0
        scroll_x = 0;
#elif STRIP_ALIGN == 1
        scroll_x = span - total;
#else
        scroll_x = (span - total) / 2;
#endif
    } else {
        int max_scroll = -(total - span);
        if (max_scroll > 0) max_scroll = 0;
        if (scroll_x > 0) scroll_x = 0;
        if (scroll_x < max_scroll) scroll_x = max_scroll;
    }
}

static int get_total_strip_width(void) {
    Client *c;
    Client *tiled[MAX_CLIENTS];
    int n = 0;
    int total = 2 * outer_gaps;
    int usable = first_mon()->width - 2 * outer_gaps;
    int col_w = (usable - inner_gaps) / 2;
    int actual_inner = usable - 2 * col_w;
    if (col_w < 200) { col_w = 200; actual_inner = inner_gaps; }
    for (c = ws_clients[workspace]; c; c = c->next) {
        if (c->state == STATE_FLOATING || c->state == STATE_FULLSCREEN || c->ispanel) continue;
        if (n < MAX_CLIENTS) tiled[n++] = c;
    }
    int i = 0;
    while (i < n) {
        if (tiled[i]->state == STATE_MAXIMIZED) total += tiled[i]->width + actual_inner;
        else total += col_w + actual_inner;
        i++;
    }
    if (total > 2 * outer_gaps) total -= actual_inner;
    return total;
}

static void arrange(void) {
    Client *c;
    Client *tiled[MAX_CLIENTS];
    int n = 0;
    int total_width = 0;
    int usable = first_mon()->width - 2 * outer_gaps;
    int col_w = (usable - inner_gaps) / 2;
    int actual_inner = usable - 2 * col_w;
    if (col_w < 200) { col_w = 200; actual_inner = inner_gaps; }
    clamp_scroll();
    {
        int w;
        for (w = 0; w < MAX_WORKSPACES; w++) {
            if (w == workspace) continue;
            for (c = ws_clients[w]; c; c = c->next) {
                int hx, hy;
                if (c->ispanel) continue;
                hx = -(int)c->width - outer_gaps - 1;
                hy = -(int)c->height - TITLE_HEIGHT - outer_gaps - 1;
                if (c->frame) XMoveWindow(dpy, c->frame, hx, hy);
                else XMoveWindow(dpy, c->window, hx, hy);
            }
        }
    }
    for (c = ws_clients[workspace]; c; c = c->next) {
        if (c->ispanel) { XRaiseWindow(dpy, c->window); continue; }
        if (c->state == STATE_FLOATING) {
            resize(c, c->x, c->y, c->width, c->height, 0);
            if (c->frame) XRaiseWindow(dpy, c->frame); else XRaiseWindow(dpy, c->window);
            continue;
        }
        if (c->state == STATE_FULLSCREEN) {
            Monitor *m = monitor_at(c->x);
            resize(c, m->x, m->y, m->width, m->height, 0);
            if (c->frame) XRaiseWindow(dpy, c->frame); else XRaiseWindow(dpy, c->window);
            continue;
        }
        if (n < MAX_CLIENTS) tiled[n++] = c;
    }
    int i = 0;
    while (i < n) {
        Client *c1 = tiled[i];
        Monitor *m = monitor_at(leftmost_mon()->x + outer_gaps + total_width + scroll_x);
        int col_x = leftmost_mon()->x + outer_gaps + total_width + scroll_x;
        int total_col_h = m->height - 2 * outer_gaps;
        int title_h = SHOW_TITLEBAR ? TITLE_HEIGHT : 0;
        c1->x = col_x;
        c1->y = m->y + outer_gaps;
        if (c1->state == STATE_MAXIMIZED) {
            c1->height = total_col_h - title_h;
            resize(c1, c1->x, c1->y, c1->width, c1->height, 0);
        } else {
            c1->width = col_w;
            c1->height = total_col_h - title_h;
            resize(c1, c1->x, c1->y, c1->width, c1->height, 0);
        }
        total_width += (c1->state == STATE_MAXIMIZED ? c1->width : col_w) + actual_inner;
        i++;
    }
}

static void tile(Monitor *m) { (void)m; arrange(); }

static void monocle(Monitor *m) {
    (void)m;
    Client *c;
    unsigned int n = 0;
    for (c = ws_clients[workspace]; c; c = c->next) if (ISVISIBLE(c)) n++;
    if (n > 0)
        for (c = ws_clients[workspace]; c; c = c->next)
            if (ISVISIBLE(c)) {
                int ch = first_mon()->height - 2 * outer_gaps - (SHOW_TITLEBAR ? TITLE_HEIGHT : 0);
                resize(c, leftmost_mon()->x + outer_gaps, leftmost_mon()->y + outer_gaps, first_mon()->width - 2 * outer_gaps, ch, 0);
            }
}

static void restack(void) {
    Client *c;
    XEvent ev;
    drawbar(selmon);
    if (!sel) { arrange(); return; }
    for (c = ws_stack[workspace]; c; c = c->next_stack) if (c->ispanel) XRaiseWindow(dpy, c->window);
    for (c = ws_stack[workspace]; c; c = c->next_stack)
        if (c->state == STATE_FULLSCREEN && ISVISIBLE(c)) {
            if (c->frame) XRaiseWindow(dpy, c->frame); else XRaiseWindow(dpy, c->window);
        }
    for (c = ws_stack[workspace]; c; c = c->next_stack)
        if (c->state == STATE_FLOATING && ISVISIBLE(c) && c != sel) {
            if (c->frame) XRaiseWindow(dpy, c->frame); else XRaiseWindow(dpy, c->window);
        }
    if (sel->state == STATE_FLOATING) {
        if (sel->frame) XRaiseWindow(dpy, sel->frame); else XRaiseWindow(dpy, sel->window);
    }
    arrange();
    while (XCheckMaskEvent(dpy, EnterWindowMask, &ev));
}

static void restack_all(void) { restack(); }

static void sync_workspace(int ws) { workspace = ws; scroll_x = 0; }

static void resize(Client *c, int x, int y, int w, int h, int interact) {
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    c->x = x;
    c->y = y;
    c->width = w;
    c->height = h;
    int title_h = (c->state == STATE_FULLSCREEN || c->ispanel || !c->frame) ? 0 : TITLE_HEIGHT;
    int frame_w = w;
    int frame_h = h + title_h;
    int client_x = 0;
    int client_y = title_h;

    if (c->frame) {
        XMoveResizeWindow(dpy, c->frame, x, y, frame_w, frame_h);
        XMoveResizeWindow(dpy, c->window, client_x, client_y, w, h);
        drawtitle(c);
    } else {
        XWindowChanges wc;
        wc.x = x;
        wc.y = y;
        wc.width = w;
        wc.height = h;
        wc.border_width = c->border_width;
        XConfigureWindow(dpy, c->window, CWX|CWY|CWWidth|CWHeight|CWBorderWidth, &wc);
    }
    configure(c);
    XFlush(dpy);
}

static void configure(Client *c) {
    XConfigureEvent ce;
    ce.type = ConfigureNotify;
    ce.display = dpy;
    ce.event = c->window;
    ce.window = c->window;
    ce.x = 0;
    ce.y = (c->state == STATE_FULLSCREEN || c->ispanel || !c->frame) ? 0 : TITLE_HEIGHT;
    ce.width = c->width;
    ce.height = c->height;
    ce.border_width = c->border_width;
    ce.above = None;
    ce.override_redirect = False;
    XSendEvent(dpy, c->window, False, StructureNotifyMask, (XEvent *)&ce);
}

static void showhide(void) {
    Client *c;
    int w;
    for (w = 0; w < MAX_WORKSPACES; w++)
        for (c = ws_clients[w]; c; c = c->next) {
            if (w == workspace) {
                if (c->frame) { XMoveWindow(dpy, c->frame, c->x, c->y); XMapWindow(dpy, c->frame); }
                else XMoveWindow(dpy, c->window, c->x, c->y);
            } else {
                int hx = -(int)c->width - outer_gaps - 1;
                int hy = -(int)c->height - TITLE_HEIGHT - outer_gaps - 1;
                if (c->frame) XMoveWindow(dpy, c->frame, hx, hy);
                else XMoveWindow(dpy, c->window, hx, hy);
            }
        }
}

static void scrollleft(const char *arg) {
    (void)arg;
    if (sel && sel->state == STATE_MAXIMIZED) togglemaximize(NULL);
    int total = get_total_strip_width();
    if (total <= display_span()) return;
    scroll_x += SCROLL_STEP;
    if (scroll_x > 0) scroll_x = -(total - display_span());
    arrange();
}

static void scrollright(const char *arg) {
    (void)arg;
    if (sel && sel->state == STATE_MAXIMIZED) togglemaximize(NULL);
    int total = get_total_strip_width();
    if (total <= display_span()) return;
    scroll_x -= SCROLL_STEP;
    if (scroll_x < -(total - display_span())) scroll_x = 0;
    arrange();
}

static void ws_up(const char *arg) {
    int prev_ws = workspace;
    if (workspace > 0) {
        lastsel[prev_ws] = sel;
        sync_workspace(workspace - 1);
        if (lastsel[workspace]) {
            focus(lastsel[workspace]);
            ensure_visible(lastsel[workspace]);
        } else {
            focus(NULL);
        }
        restack_all();
        updateworkspaces();
    }
}

static void ws_down(const char *arg) {
    int prev_ws = workspace;
    if (workspace < MAX_WORKSPACES - 1) {
        lastsel[prev_ws] = sel;
        sync_workspace(workspace + 1);
        if (lastsel[workspace]) {
            focus(lastsel[workspace]);
            ensure_visible(lastsel[workspace]);
        } else {
            focus(NULL);
        }
        restack_all();
        updateworkspaces();
    }
}

static void setgaps(const char *arg) {
    if (arg[0] == '0') { inner_gaps = INNER_GAP; outer_gaps = OUTER_GAP; }
    else if (arg[0] == '-') { inner_gaps -= 2; outer_gaps -= 2; }
    else if (arg[0] == '+') { inner_gaps += 2; outer_gaps += 2; }
    if (inner_gaps < 0) inner_gaps = 0;
    if (outer_gaps < 0) outer_gaps = 0;
    restack_all();
}

static void ensure_visible(Client *c) {
    Client *cl;
    int pos = 0, found = 0;
    int usable = first_mon()->width - 2 * outer_gaps;
    int col_w = (usable - inner_gaps) / 2;
    int actual_inner = usable - 2 * col_w;
    if (col_w < 200) { col_w = 200; actual_inner = inner_gaps; }
    int win_w;
    if (!c || c->state == STATE_FLOATING || c->ispanel) return;
    for (cl = ws_clients[workspace]; cl; cl = cl->next) {
        if (cl->state == STATE_FLOATING || cl->ispanel) continue;
        if (cl == c) { found = 1; break; }
        if (cl->state == STATE_MAXIMIZED) pos += cl->width + actual_inner;
        else if (cl->state != STATE_FULLSCREEN) pos += col_w + actual_inner;
    }
    if (!found) return;
    win_w = c->state == STATE_MAXIMIZED ? c->width : col_w;
    {
        int win_left = leftmost_mon()->x + outer_gaps + pos + scroll_x;
        int win_right = win_left + win_w;
        int bound_left = leftmost_mon()->x + outer_gaps;
        int bound_right = leftmost_mon()->x + display_span() - outer_gaps;
        if (win_left < bound_left) scroll_x += bound_left - win_left;
        else if (win_right > bound_right) scroll_x -= win_right - bound_right;
    }
    clamp_scroll();
}

static Client *next_visible(Client *from, int dir) {
    Client *c = dir > 0 ? from->next : from->prev;
    while (c && !is_tiled(c)) c = dir > 0 ? c->next : c->prev;
    if (c) return c;
    if (dir > 0) {
        for (c = ws_clients[workspace]; c && !is_tiled(c); c = c->next);
        return c != from ? c : NULL;
    }
    {
        Client *last = NULL;
        for (c = ws_clients[workspace]; c; c = c->next) if (is_tiled(c)) last = c;
        return last != from ? last : NULL;
    }
}

static void focusleft(const char *arg) {
    Client *c = NULL;
    int sx;
    (void)arg;
    if (!sel) {
        for (c = ws_clients[workspace]; c && !is_tiled(c); c = c->next);
        if (c) focus(c);
        return;
    }
    c = next_visible(sel, -1);
    if (c) {
        sx = scroll_x;
        focus(c);
        ensure_visible(c);
        if (scroll_x != sx) restack();
    }
}

static void focusright(const char *arg) {
    Client *c = NULL;
    int sx;
    (void)arg;
    if (!sel) {
        for (c = ws_clients[workspace]; c && !is_tiled(c); c = c->next);
        if (c) focus(c);
        return;
    }
    c = next_visible(sel, 1);
    if (c) {
        sx = scroll_x;
        focus(c);
        ensure_visible(c);
        if (scroll_x != sx) restack();
    }
}

static void attach(Client *c) {
    if (INSERT_END) {
        Client *last;
        for (last = ws_clients[c->workspace]; last && last->next; last = last->next);
        if (last) {
            last->next = c;
            c->prev = last;
        } else {
            ws_clients[c->workspace] = c;
            c->prev = NULL;
        }
    } else {
        c->next = ws_clients[c->workspace];
        if (ws_clients[c->workspace]) ws_clients[c->workspace]->prev = c;
        ws_clients[c->workspace] = c;
        c->prev = NULL;
    }
}

static void attachstack(Client *c) {
    c->next_stack = ws_stack[c->workspace];
    if (ws_stack[c->workspace]) ws_stack[c->workspace]->prev_stack = c;
    ws_stack[c->workspace] = c;
    c->prev_stack = NULL;
}

static void move_client_workspace(Client *c, int ws) {
    int old = c->workspace;
    if (old == ws) return;
    if (c->prev) c->prev->next = c->next;
    if (c->next) c->next->prev = c->prev;
    if (c == ws_clients[old]) ws_clients[old] = c->next;
    if (c->next_stack) c->next_stack->prev_stack = c->prev_stack;
    if (c->prev_stack) c->prev_stack->next_stack = c->next_stack;
    if (c == ws_stack[old]) ws_stack[old] = c->next_stack;
    c->next = c->prev = c->next_stack = c->prev_stack = NULL;
    c->workspace = ws;
    attach(c);
    attachstack(c);
}

static void manage(Window w, XWindowAttributes *wa) {
    Client *c;
    Window trans = None;
    XWindowChanges wc;
    c = calloc(1, sizeof(Client));
    if (!c) die("calloc:");
    c->window = w;
    c->x = c->orig_x = wa->x;
    c->y = c->orig_y = wa->y;
    c->orig_width = wa->width;
    c->height = c->orig_height = wa->height;
    Monitor *m = selmon;
    { int px, py;
      if (getrootptr(&px, &py)) m = pointtomon(px, py); }
    c->state = STATE_MAXIMIZED;
    c->prev_state = STATE_MAXIMIZED;
    c->width = (first_mon()->width - 2 * outer_gaps) * NEW_WINDOW_WIDTH_PERCENT / 100;
    if (c->width < 200) c->width = 200;
    c->workspace = workspace;
    {
        long ws = getdesktop(w);
        if (ws >= 0 && ws < MAX_WORKSPACES)
            c->workspace = (int)ws;
    }
    c->monitor = m;
    c->mapped = 1;
    c->border_width = BORDER_WIDTH;
    updatesizehints(c);
    updatetitle(c);
    updatewindowtype(c);
    c->prev_state = c->state;
    updatewmhints(c);
    XSelectInput(dpy, w, EnterWindowMask|FocusChangeMask|PropertyChangeMask|StructureNotifyMask);
    grabbuttons(c, 0);

    int is_transient = (XGetTransientForHint(dpy, w, &trans) && trans != None);
    if (is_transient)
        c->state = STATE_FLOATING;

    if (c->ispanel || is_transient || !SHOW_TITLEBAR) {
        c->frame = None;
        XSetWindowBorder(dpy, w, c->border_width > 0 ? c->border_width : 0);
    } else {
        XSetWindowAttributes frame_attr;
        frame_attr.override_redirect = True;
        frame_attr.background_pixel = 0;
        frame_attr.event_mask = ButtonPressMask | ExposureMask;
        c->frame = XCreateWindow(dpy, root, c->x, c->y, c->width, c->height + TITLE_HEIGHT, 0,
                                 CopyFromParent, InputOutput, CopyFromParent,
                                 CWOverrideRedirect | CWBackPixel | CWEventMask, &frame_attr);
        XSelectInput(dpy, c->frame, ButtonPressMask | ExposureMask);
        XReparentWindow(dpy, w, c->frame, 0, TITLE_HEIGHT);
        wc.border_width = 0;
        XConfigureWindow(dpy, w, CWBorderWidth, &wc);
        c->border_width = 0;
    }

    attach(c);
    attachstack(c);
    XChangeProperty(dpy, root, XInternAtom(dpy, "_NET_CLIENT_LIST", False), XA_WINDOW, 32,
        PropModeAppend, (unsigned char *)&(c->window), 1);
    XChangeProperty(dpy, root, XInternAtom(dpy, "_NET_CLIENT_LIST_STACKING", False), XA_WINDOW, 32,
        PropModeAppend, (unsigned char *)&(c->window), 1);
    setclientstate(c, NormalState);
    if (c->state == STATE_FULLSCREEN) {
        if (c->frame) XRaiseWindow(dpy, c->frame);
        else XRaiseWindow(dpy, c->window);
    }
    if (c->frame) {
        XMapWindow(dpy, c->frame);
        XMapWindow(dpy, c->window);
    } else {
        XMapWindow(dpy, c->window);
    }
    if (!c->ispanel) {
        focus(c);
        ensure_visible(c);
    }
    restack();
    updateworkspaces();
}

static void unmanage(Client *c, int destroyed) {
    int i, ws = c->workspace;
    Client *nextfocus = NULL;
    if (c == sel) {
        if (c->prev && is_tiled(c->prev)) nextfocus = c->prev;
        else if (c->next && is_tiled(c->next)) nextfocus = c->next;
        else {
            Client *cl;
            for (cl = ws_clients[ws]; cl && cl != c; cl = cl->next)
                if (is_tiled(cl)) { nextfocus = cl; break; }
        }
        sel = NULL;
    } else {
        nextfocus = sel;
    }
    for (i = 0; i < MAX_WORKSPACES; i++)
        if (lastsel[i] == c) lastsel[i] = NULL;
    if (c->prev) c->prev->next = c->next;
    if (c->next) c->next->prev = c->prev;
    if (c == ws_clients[ws]) ws_clients[ws] = c->next;
    if (c->next_stack) c->next_stack->prev_stack = c->prev_stack;
    if (c->prev_stack) c->prev_stack->next_stack = c->next_stack;
    if (c == ws_stack[ws]) ws_stack[ws] = c->next_stack;
    if (!destroyed) {
        XSetErrorHandler(xerrordummy);
        XSelectInput(dpy, c->window, NoEventMask);
        if (c->frame) {
            XReparentWindow(dpy, c->window, root, c->x, c->y + TITLE_HEIGHT);
            XDestroyWindow(dpy, c->frame);
        } else {
            XWindowChanges wc;
            wc.border_width = c->border_width;
            XConfigureWindow(dpy, c->window, CWBorderWidth, &wc);
        }
        XUngrabButton(dpy, AnyButton, AnyModifier, c->window);
        setclientstate(c, WithdrawnState);
        XSetErrorHandler(xerror);
        XFlush(dpy);
    } else {
        if (c->frame) XDestroyWindow(dpy, c->frame);
    }
    free(c);
    XUngrabKeyboard(dpy, CurrentTime);
    focus(nextfocus);
    updateclientlist();
    restack();
    updateworkspaces();
}

static void killclient(const char *arg) {
    if (!sel) return;
    if (!sendevent(sel, wmatom[WMDelete])) {
        XSetErrorHandler(xerrordummy);
        XKillClient(dpy, sel->window);
        XSync(dpy, False);
        XSetErrorHandler(xerror);
    }
}

static void setfullscreen(Client *c, int fullscreen) {
    if (fullscreen && c->state != STATE_FULLSCREEN) {
        c->prev_state = c->state;
        c->state = STATE_FULLSCREEN;
        c->orig_x = c->x;
        c->orig_y = c->y;
        c->orig_width = c->width;
        c->orig_height = c->height;
        c->orig_border_width = c->border_width;
        c->border_width = 0;
        resize(c, (c->monitor ? c->monitor : selmon)->x, (c->monitor ? c->monitor : selmon)->y,
            (c->monitor ? c->monitor : selmon)->width, (c->monitor ? c->monitor : selmon)->height, 0);
        if (c->frame) XRaiseWindow(dpy, c->frame);
        else XRaiseWindow(dpy, c->window);
        Atom fsatom[1] = { netatom[NetWMStateFullScreen] };
        XChangeProperty(dpy, c->window, netatom[NetWMState], XA_ATOM, 32,
            PropModeReplace, (unsigned char *)fsatom, 1);
    } else if (!fullscreen && c->state == STATE_FULLSCREEN) {
        c->state = c->prev_state;
        c->x = c->orig_x;
        c->y = c->orig_y;
        c->width = c->orig_width;
        c->height = c->orig_height;
        c->border_width = c->orig_border_width;
        resize(c, c->x, c->y, c->width, c->height, 0);
        XChangeProperty(dpy, c->window, netatom[NetWMState], XA_ATOM, 32,
            PropModeReplace, (unsigned char *)NULL, 0);
    }
}

static void togglefullscreen(const char *arg) {
    if (!sel) return;
    setfullscreen(sel, sel->state != STATE_FULLSCREEN);
    restack();
}

static void togglemaximize(const char *arg) {
    Client *c = sel;
    if (!c) return;
    if (c->state == STATE_MAXIMIZED) {
        c->state = STATE_NORMAL;
        c->width = c->orig_width;
        c->height = c->orig_height;
    } else {
        if (c->state == STATE_FULLSCREEN) setfullscreen(c, 0);
        c->orig_width = c->width;
        c->orig_height = c->height;
        c->state = STATE_MAXIMIZED;
        c->width = first_mon()->width - 2 * outer_gaps;
    }
    focus(c);
    ensure_visible(c);
    restack();
}

static void togglefloating(const char *arg) {
    Client *c = sel;
    if (!c) return;
    if (c->state == STATE_FULLSCREEN) setfullscreen(c, 0);
    if (c->state == STATE_MAXIMIZED) {
        c->state = STATE_FLOATING;
        c->x = c->orig_x;
        c->y = c->orig_y;
        c->width = c->orig_width;
        c->height = c->orig_height;
        if (c->width < 100 || c->height < 100) {
            c->width = (selmon->width - 2 * outer_gaps) / 2;
            c->height = (selmon->height - 2 * outer_gaps) / 2 - (SHOW_TITLEBAR ? TITLE_HEIGHT : 0);
            c->x = selmon->x + (selmon->width - c->width) / 2;
            c->y = selmon->y + (selmon->height - c->height) / 2;
        }
    } else if (c->state == STATE_FLOATING) {
        c->state = STATE_NORMAL;
    } else {
        c->orig_x = c->x;
        c->orig_y = c->y;
        c->orig_width = c->width;
        c->orig_height = c->height;
        c->state = STATE_FLOATING;
        c->width = (selmon->width - 2 * outer_gaps) / 2;
        c->height = (selmon->height - 2 * outer_gaps) / 2 - (SHOW_TITLEBAR ? TITLE_HEIGHT : 0);
        c->x = selmon->x + (selmon->width - c->width) / 2;
        c->y = selmon->y + (selmon->height - c->height) / 2;
    }
    restack();
}

static void zoom(const char *arg) {
    Client *c = sel;
    if (!c || c->state != STATE_NORMAL) return;
    if (c != ws_clients[c->workspace]) {
        if (c->prev) c->prev->next = c->next;
        if (c->next) c->next->prev = c->prev;
        c->next = ws_clients[c->workspace];
        c->prev = NULL;
        ws_clients[c->workspace]->prev = c;
        ws_clients[c->workspace] = c;
    }
    focus(c);
    restack();
}

static void tag(const char *arg) {
    int tag;
    if (!sel) return;
    tag = arg[0] - '0';
    if (tag >= 0 && tag < MAX_WORKSPACES)
        move_client_workspace(sel, tag);
    focus(NULL);
    restack_all();
    updateworkspaces();
}

static void toggletag(const char *arg) {
    int tag;
    if (!sel) return;
    tag = arg[0] - '0';
    if (tag >= 0 && tag < MAX_WORKSPACES) {
        if (sel->workspace == tag) move_client_workspace(sel, 0);
        else move_client_workspace(sel, tag);
    }
    focus(NULL);
    restack_all();
    updateworkspaces();
}

static void view(const char *arg) {
    int tag;
    int prev_ws = workspace;
    lastsel[prev_ws] = sel;
    if (arg == NULL) {
        sync_workspace(workspace ? 0 : 1);
    } else {
        tag = arg[0] - '0';
        if (tag >= 0 && tag < MAX_WORKSPACES) sync_workspace(tag);
    }
    if (lastsel[workspace]) {
        focus(lastsel[workspace]);
        ensure_visible(lastsel[workspace]);
    } else {
        focus(NULL);
    }
    restack_all();
    updateworkspaces();
}

static void toggleview(const char *arg) {
    int tag;
    tag = arg[0] - '0';
    if (tag >= 0 && tag < MAX_WORKSPACES) {
        if (workspace == tag) sync_workspace(0);
        else sync_workspace(tag);
    }
    focus(NULL);
    restack_all();
    updateworkspaces();
}

static void tagmon(const char *arg) {
    if (!sel || !mons->next) return;
    sendmon(sel, arg[0] == '-' ? selmon->prev : selmon->next);
}

static void sendmon(Client *c, Monitor *m) {
    if (c->monitor == m) return;
    c->monitor = m;
    selmon = m;
    focus(c);
    restack_all();
    updateworkspaces();
}

typedef struct {
    Client *first;
    Client *last;
    int count;
} ColumnInfo;

static int get_columns(ColumnInfo *cols, int max_cols) {
    Client *c;
    Client *tiled[MAX_CLIENTS];
    int n = 0;
    int num_cols = 0;

    for (c = ws_clients[workspace]; c; c = c->next) {
        if (c->state == STATE_FLOATING || c->state == STATE_FULLSCREEN || c->ispanel)
            continue;
        if (n < MAX_CLIENTS)
            tiled[n++] = c;
    }

    int i = 0;
    while (i < n && num_cols < max_cols) {
        cols[num_cols].first = tiled[i];
        cols[num_cols].last = tiled[i];
        cols[num_cols].count = 1;
        num_cols++;
        i++;
    }
    return num_cols;
}

static void movemouse(const char *arg) {
    int x, y, ocx, ocy, nx = 0, ny = 0;
    Client *c;
    XEvent ev;
    Time lasttime = 0;
    if (!(c = sel)) return;
    if (c->state == STATE_FULLSCREEN) return;

    restack();
    ocx = c->x;
    ocy = c->y;
    if (XGrabPointer(dpy, root, False, MOUSEMASK, GrabModeAsync, GrabModeAsync,
        None, cursor_move, CurrentTime) != GrabSuccess) return;
    if (!getrootptr(&x, &y)) return;

    int orig_scroll_x = scroll_x;
    int dragging = 0;

    if (SHOW_MOVE_INDICATOR && indicator_win != None) {
        int title_h = (c->state == STATE_FULLSCREEN || c->ispanel || !c->frame) ? 0 : TITLE_HEIGHT;
        XMoveResizeWindow(dpy, indicator_win, c->x, c->y, c->width, c->height + title_h);
        XMapWindow(dpy, indicator_win);
        XRaiseWindow(dpy, indicator_win);
    }

    do {
        XMaskEvent(dpy, MOUSEMASK|ExposureMask|SubstructureRedirectMask, &ev);
        switch (ev.type) {
        case DestroyNotify:
        case UnmapNotify:
            if (ev.xdestroywindow.window == c->window || ev.xdestroywindow.window == c->frame)
                goto done_move;
            handler[ev.type](&ev);
            break;
        case ConfigureRequest:
        case Expose:
        case MapRequest:
            handler[ev.type](&ev);
            break;
        case MotionNotify:
            if ((ev.xmotion.time - lasttime) <= (1000 / 60)) continue;
            lasttime = ev.xmotion.time;

            if (c->state == STATE_FLOATING) {
                nx = ocx + (ev.xmotion.x - x);
                ny = ocy + (ev.xmotion.y - y);
                if (abs(selmon->x + outer_gaps - nx) < SNAP) nx = selmon->x + outer_gaps;
                else if (abs((selmon->x + selmon->width - outer_gaps) - (nx + c->width)) < SNAP)
                    nx = selmon->x + selmon->width - outer_gaps - c->width;
                if (abs(selmon->y + outer_gaps - ny) < SNAP) ny = selmon->y + outer_gaps;
                else if (abs((selmon->y + selmon->height - outer_gaps) - (ny + c->height)) < SNAP)
                    ny = selmon->y + selmon->height - outer_gaps - c->height;
                resize(c, nx, ny, c->width, c->height, 1);
            } else {
                int dx = ev.xmotion.x - x;
                int dy = ev.xmotion.y - y;

                if (!dragging && (abs(dx) > SNAP || abs(dy) > SNAP))
                    dragging = 1;

                if (dragging && abs(dy) > SNAP) {
                    scroll_x = orig_scroll_x + dx;

                    clamp_scroll();
                    arrange();
                } else if (dragging) {
                    int usable = first_mon()->width - 2 * outer_gaps;
                    int col_w = (usable - inner_gaps) / 2;
                    int actual_inner = usable - 2 * col_w;
                    if (col_w < 200) { col_w = 200; actual_inner = inner_gaps; }

                    int win_w = (c->state == STATE_MAXIMIZED) ? c->width : col_w;
                    int threshold = win_w / 4;

                    ColumnInfo cols[MAX_CLIENTS];
                    int num_cols = get_columns(cols, MAX_CLIENTS);
                    int c_col = -1;
                    for (int ci = 0; ci < num_cols; ci++) {
                        if (c == cols[ci].first || c == cols[ci].last) {
                            c_col = ci;
                            break;
                        }
                    }

                    if (dx > threshold && c_col >= 0 && c_col + 1 < num_cols) {
                        Client *t_last = cols[c_col + 1].last;
                        if (c->prev) c->prev->next = c->next;
                        if (c->next) c->next->prev = c->prev;
                        if (c == ws_clients[workspace]) ws_clients[workspace] = c->next;
                        c->prev = t_last;
                        c->next = t_last->next;
                        if (t_last->next) t_last->next->prev = c;
                        t_last->next = c;
                        x += win_w + actual_inner;
                        ocx = c->x;
                        arrange();
                    } else if (dx < -threshold && c_col > 0) {
                        Client *t_first = cols[c_col - 1].first;
                        if (c->prev) c->prev->next = c->next;
                        if (c->next) c->next->prev = c->prev;
                        if (c == ws_clients[workspace]) ws_clients[workspace] = c->next;
                        c->prev = t_first->prev;
                        c->next = t_first;
                        if (t_first->prev) t_first->prev->next = c;
                        else ws_clients[workspace] = c;
                        t_first->prev = c;
                        x -= win_w + actual_inner;
                        ocx = c->x;
                        arrange();
                    }
                }
            }
            if (SHOW_MOVE_INDICATOR && indicator_win != None) {
                int title_h = (c->state == STATE_FULLSCREEN || c->ispanel || !c->frame) ? 0 : TITLE_HEIGHT;
                int ix = (c->state == STATE_FLOATING) ? nx : c->x;
                int iy = (c->state == STATE_FLOATING) ? ny : c->y;
                XMoveResizeWindow(dpy, indicator_win, ix, iy, c->width, c->height + title_h);
                XRaiseWindow(dpy, indicator_win);
            }
            break;
        }
    } while (ev.type != ButtonRelease);
done_move:
    if (SHOW_MOVE_INDICATOR && indicator_win != None)
        XUnmapWindow(dpy, indicator_win);
    XUngrabPointer(dpy, CurrentTime);
}

static void resizemouse(const char *arg) {
    int nw, nh;
    Client *c;
    XEvent ev;
    Time lasttime = 0;
    if (!(c = sel)) return;
    if (c->state == STATE_FULLSCREEN) return;
    
    restack();
    if (XGrabPointer(dpy, root, False, MOUSEMASK, GrabModeAsync, GrabModeAsync,
        None, cursor_resize, CurrentTime) != GrabSuccess) return;
    XWarpPointer(dpy, None, c->window, 0, 0, 0, 0, c->width - 1, c->height - 1);
    do {
        XMaskEvent(dpy, MOUSEMASK|ExposureMask|SubstructureRedirectMask, &ev);
        switch (ev.type) {
        case DestroyNotify:
        case UnmapNotify:
            if (ev.xdestroywindow.window == c->window || ev.xdestroywindow.window == c->frame)
                goto done_resize;
            handler[ev.type](&ev);
            break;
        case ConfigureRequest:
        case Expose:
        case MapRequest:
            handler[ev.type](&ev);
            break;
        case MotionNotify:
            if ((ev.xmotion.time - lasttime) <= (1000 / 60)) continue;
            lasttime = ev.xmotion.time;
            
            nw = ev.xmotion.x - c->x + 1;
            if (nw < 1) nw = 1;
            nh = ev.xmotion.y - c->y + 1;
            if (nh < 1) nh = 1;
            
            if (c->state == STATE_FLOATING) {
                if (c->x + nw > selmon->x + selmon->width - outer_gaps)
                    nw = selmon->x + selmon->width - outer_gaps - c->x;
                if (c->y + nh > selmon->y + selmon->height - outer_gaps)
                    nh = selmon->y + selmon->height - outer_gaps - c->y;
                resize(c, c->x, c->y, nw, nh, 1);
            } else {
                c->state = STATE_MAXIMIZED;
                c->width = nw;
                c->height = nh;
                
                clamp_scroll();
                arrange();
            }
            break;
        }
    } while (ev.type != ButtonRelease);
done_resize:
    XWarpPointer(dpy, None, c->window, 0, 0, 0, 0, c->width - 1, c->height - 1);
    XUngrabPointer(dpy, CurrentTime);
    while (XCheckMaskEvent(dpy, EnterWindowMask, &ev));
}

static void spawn(const char *arg) {
    if (fork() == 0) {
        if (dpy) close(ConnectionNumber(dpy));
        setsid();
        execlp("/bin/sh", "sh", "-c", arg, NULL);
        die("mriya: execvp %s", arg);
    }
}

static void drawbar(Monitor *m) {
    XClearWindow(dpy, root);
}

static void drawtitle(Client *c) {
    if (!c->frame || c->state == STATE_FULLSCREEN) return;
    int th = TITLE_HEIGHT;
    int fw = c->width;

    XSetForeground(dpy, gc, (c == sel) ? col_title_active_bg : col_title_inactive_bg);
    XFillRectangle(dpy, c->frame, gc, 0, 0, fw, th);

    #if SHOW_TITLE
    if (c->title[0]) {
        XSetForeground(dpy, gc, (c == sel) ? col_title_active_fg : col_title_inactive_fg);
        int len = strlen(c->title);
        XDrawString(dpy, c->frame, gc, 4, th - 4, c->title, len > 60 ? 60 : len);
    }
    #endif

    #if SHOW_BUTTONS
    int bx = fw - BUTTON_SIZE - BUTTON_MARGIN;
    int by = BUTTON_MARGIN;
    XSetForeground(dpy, gc, (c == sel) ? col_title_active_fg : col_title_inactive_fg);
    XDrawRectangle(dpy, c->frame, gc, bx, by, BUTTON_SIZE, BUTTON_SIZE);
    XDrawLine(dpy, c->frame, gc, bx+2, by+2, bx+BUTTON_SIZE-3, by+BUTTON_SIZE-3);
    XDrawLine(dpy, c->frame, gc, bx+2, by+BUTTON_SIZE-3, bx+BUTTON_SIZE-3, by+2);
    bx = fw - 2*BUTTON_SIZE - 2*BUTTON_MARGIN;
    XDrawRectangle(dpy, c->frame, gc, bx, by, BUTTON_SIZE, BUTTON_SIZE);
    XDrawRectangle(dpy, c->frame, gc, bx+2, by+2, BUTTON_SIZE-5, BUTTON_SIZE-5);
    #endif

    if (BORDER_WIDTH > 0) {
        XSetForeground(dpy, gc, (c == sel) ? col_sel_outer_border : col_norm_outer_border);
        int frame_h = c->height + th;
        int i;
        for (i = 0; i < OUTER_BORDER_WIDTH; i++)
            XDrawRectangle(dpy, c->frame, gc, i, i, fw - 2*i - 1, frame_h - 2*i - 1);
        XSetForeground(dpy, gc, (c == sel) ? col_sel_inner_border : col_norm_inner_border);
        for (i = OUTER_BORDER_WIDTH; i < BORDER_WIDTH; i++)
            XDrawRectangle(dpy, c->frame, gc, i, i, fw - 2*i - 1, frame_h - 2*i - 1);
    }
}

static void buttonpress(XEvent *e) {
    unsigned int i;
    Client *c;
    XButtonPressedEvent *ev = &e->xbutton;

    if ((c = wintoclient(ev->window))) {
        if (!c->ispanel && c != sel) {
            focus(c);
            restack();
        }
    } else if ((c = frametoclient(ev->window))) {
        if (!c->ispanel && c != sel) {
            focus(c);
            restack();
        }
        #if SHOW_BUTTONS
        int fx, fy;
        Window child;
        XTranslateCoordinates(dpy, ev->window, c->frame, ev->x, ev->y, &fx, &fy, &child);
        if (fy >= 0 && fy < TITLE_HEIGHT) {
            unsigned int fw = c->width;
            if (fx >= (int)(fw - BUTTON_SIZE - BUTTON_MARGIN) && fx <= (int)(fw - BUTTON_MARGIN)) {
                killclient(NULL);
                return;
            } else if (fx >= (int)(fw - 2*BUTTON_SIZE - 2*BUTTON_MARGIN) && fx <= (int)(fw - BUTTON_SIZE - 2*BUTTON_MARGIN)) {
                togglemaximize(NULL);
                return;
            }
        }
        #endif
        XAllowEvents(dpy, ReplayPointer, CurrentTime);
        return;
    } else if (ev->window == root) {
        Window child;
        int rx, ry, cx, cy;
        unsigned int mask;
        if (XQueryPointer(dpy, root, &child, &child, &rx, &ry, &cx, &cy, &mask))
            if ((c = wintoclient(child))) {
                if (!c->ispanel && c != sel) {
                    focus(c);
                    restack();
                }
            }
    }

    for (i = 0; i < LENGTH(buttons); i++)
        if (buttons[i].func && buttons[i].button == ev->button
            && CLEANMASK(buttons[i].mod) == CLEANMASK(ev->state))
            buttons[i].func(buttons[i].arg);
    XAllowEvents(dpy, ReplayPointer, CurrentTime);
}

static void enternotify(XEvent *e) {
#if !FOCUS_ON_MOUSE_HOVER
    (void)e;
    return;
#else
    XCrossingEvent *ev = &e->xcrossing;
    Client *c;
    if ((ev->mode != NotifyNormal || ev->detail == NotifyInferior) && ev->window != root)
        return;
    if ((c = wintoclient(ev->window)) && c->workspace == workspace && !c->ispanel) {
        focus(c);
        restack();
    }
#endif
}

static void expose(XEvent *e) {
    XExposeEvent *ev = &e->xexpose;
    Client *c;
    if (ev->count == 0 && (c = frametoclient(ev->window)))
        drawtitle(c);
}

static void clientmessage(XEvent *e) {
    XClientMessageEvent *cme = &e->xclient;
    Client *c = wintoclient(cme->window);
    if (!c) return;
    if (cme->message_type == wmatom[WMProtocols] && cme->data.l[0] == wmatom[WMDelete])
        killclient(NULL);
    else if (cme->message_type == XInternAtom(dpy, "_NET_ACTIVE_WINDOW", False)) {
        if (c != sel) { focus(c); restack(); }
    }
    else if (cme->message_type == netatom[NetWMState]) {
        unsigned long action = cme->data.l[0];
        Atom prop1 = cme->data.l[1];
        Atom prop2 = cme->data.l[2];
        int target_fs = -1;
        if (prop1 == netatom[NetWMStateFullScreen] || prop2 == netatom[NetWMStateFullScreen]) {
            if (action == 0)               target_fs = 0;
            else if (action == 1)          target_fs = 1;
            else if (action == 2)          target_fs = (c->state != STATE_FULLSCREEN);
            if (target_fs != -1) {
                setfullscreen(c, target_fs);
                restack();
            }
        }
    }
}

static void configurenotify(XEvent *e) {
    XConfigureEvent *ev = &e->xconfigure;
    if (ev->window == root) {
        sw = ev->width;
        sh = ev->height;
        if (updategeom()) {
            Monitor *mm;
            XClearWindow(dpy, root);
            restack();
        }
    }
}

static void configurerequest(XEvent *e) {
    XConfigureRequestEvent *ev = &e->xconfigurerequest;
    XWindowChanges wc;
    Client *c = wintoclient(ev->window);
    if (c) {
        if (ev->value_mask & CWBorderWidth && !c->frame)
            c->border_width = ev->border_width > 0 ? ev->border_width : 0;
        if (c->state == STATE_FLOATING) {
            if (ev->value_mask & CWX) c->x = ev->x;
            if (ev->value_mask & CWY) c->y = ev->y;
            if (ev->value_mask & CWWidth) c->width = ev->width > 0 ? ev->width : 1;
            if (ev->value_mask & CWHeight) c->height = ev->height > 0 ? ev->height : 1;
            if (c->workspace == workspace) resize(c, c->x, c->y, c->width, c->height, 0);
        } else {
            configure(c);
        }
    } else {
        wc.x = ev->x; wc.y = ev->y; wc.width = ev->width; wc.height = ev->height;
        wc.border_width = ev->border_width;
        wc.sibling = ev->above; wc.stack_mode = ev->detail;
        XConfigureWindow(dpy, ev->window, ev->value_mask, &wc);
    }
}

static void destroynotify(XEvent *e) {
    XDestroyWindowEvent *ev = &e->xdestroywindow;
    Client *c = wintoclient(ev->window);
    if (c) unmanage(c, 1);
}

static void focusin(XEvent *e) {
    XFocusChangeEvent *ev = &e->xfocus;
    if (sel && ev->window != sel->window) setfocus(sel);
}

static void keypress(XEvent *e) {
    unsigned int i;
    KeySym keysym;
    XKeyEvent *ev = &e->xkey;
    keysym = XkbKeycodeToKeysym(dpy, ev->keycode, 0, 0);
    for (i = 0; i < LENGTH(keys); i++)
        if (keysym == keys[i].keysym && CLEANMASK(keys[i].mod) == CLEANMASK(ev->state) && keys[i].func)
            keys[i].func(keys[i].arg);
}

static void mappingnotify(XEvent *e) {
    XMappingEvent *ev = &e->xmapping;
    XRefreshKeyboardMapping(ev);
    if (ev->request == MappingKeyboard || ev->request == MappingModifier) {
        if (ev->request == MappingModifier) updatenumlockmask();
        grabkeys();
    }
}

static void maprequest(XEvent *e) {
    static XWindowAttributes wa;
    XMapRequestEvent *ev = &e->xmaprequest;
    if (!XGetWindowAttributes(dpy, ev->window, &wa)) return;
    if (wa.override_redirect) return;
    if (!wintoclient(ev->window)) manage(ev->window, &wa);
}

static void motionnotify(XEvent *e) {
}

static void propertynotify(XEvent *e) {
    Client *c;
    Window trans;
    XPropertyEvent *ev = &e->xproperty;
    if ((ev->window == root) && (ev->atom == XA_WM_NAME)) updatestatus();
    else if (ev->state == PropertyDelete) return;
    else if ((c = wintoclient(ev->window))) {
        switch (ev->atom) {
        case XA_WM_TRANSIENT_FOR:
            XGetTransientForHint(dpy, c->window, &trans);
            if (c->state == STATE_NORMAL && trans) c->state = STATE_FLOATING;
            break;
        case XA_WM_NORMAL_HINTS:
            updatesizehints(c);
            break;
        case XA_WM_HINTS:
            updatewmhints(c);
            drawbar(selmon);
            break;
        }
        if (ev->atom == XA_WM_NAME || ev->atom == XInternAtom(dpy, "_NET_WM_NAME", False)) {
            updatetitle(c);
            drawbar(selmon);
        }
        if (ev->atom == netatom[NetWMWindowType])
            updatewindowtype(c);
    }
}

static void unmapnotify(XEvent *e) {
    XUnmapEvent *ev = &e->xunmap;
    Client *c = wintoclient(ev->window);
    if (!c) return;
    if (ev->send_event) setclientstate(c, WithdrawnState);
    else unmanage(c, 0);
}

static void checkotherwm(void) {
    xerrorxlib = XSetErrorHandler(xerrorstart);
    XSelectInput(dpy, DefaultRootWindow(dpy), SubstructureRedirectMask);
    XSync(dpy, False);
    XSetErrorHandler(xerror);
    XSync(dpy, False);
}

static int xerrorstart(Display *dpy, XErrorEvent *ee) {
    die("mriya: another window manager is already running");
    return -1;
}

static int xerror(Display *dpy, XErrorEvent *ee) {
    if (ee->error_code == BadWindow || ee->error_code == BadMatch
        || ee->error_code == BadDrawable || ee->error_code == BadAccess
        || ee->error_code == BadValue || ee->error_code == BadAtom)
        return 0;
    fprintf(stderr, "mriya: fatal error: request code=%d, error code=%d\n",
        ee->request_code, ee->error_code);
    return xerrorxlib(dpy, ee);
}

static int xerrordummy(Display *dpy, XErrorEvent *ee) {
    return 0;
}

static void initatoms(void) {
    wmatom[WMProtocols] = XInternAtom(dpy, "WM_PROTOCOLS", False);
    wmatom[WMDelete] = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
    wmatom[WMState] = XInternAtom(dpy, "WM_STATE", False);
    wmatom[WMTakeFocus] = XInternAtom(dpy, "WM_TAKE_FOCUS", False);

    netatom[NetWMWindowType] = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE", False);
    netatom[NetWMWindowTypeDock] = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DOCK", False);
    netatom[NetWMWindowTypeDialog] = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DIALOG", False);
    netatom[NetWMWindowTypeToolbar] = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_TOOLBAR", False);
    netatom[NetWMWindowTypeMenu] = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_MENU", False);
    netatom[NetWMWindowTypeSplash] = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_SPLASH", False);
    netatom[NetWMWindowTypeUtility] = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_UTILITY", False);
    netatom[NetWMWindowTypeNotification] = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_NOTIFICATION", False);
    netatom[NetWMState] = XInternAtom(dpy, "_NET_WM_STATE", False);
    netatom[NetWMStateFullScreen] = XInternAtom(dpy, "_NET_WM_STATE_FULLSCREEN", False);
    netatom[NetWMStrutPartial] = XInternAtom(dpy, "_NET_WM_STRUT_PARTIAL", False);
    netatom[NetWMStrut] = XInternAtom(dpy, "_NET_WM_STRUT", False);
    netatom[NetActiveWindow] = XInternAtom(dpy, "_NET_ACTIVE_WINDOW", False);
    netatom[NetNumberOfDesktops] = XInternAtom(dpy, "_NET_NUMBER_OF_DESKTOPS", False);
    netatom[NetDesktopNames] = XInternAtom(dpy, "_NET_DESKTOP_NAMES", False);
    netatom[NetCurrentDesktop] = XInternAtom(dpy, "_NET_CURRENT_DESKTOP", False);
    netatom[NetWMDesktop] = XInternAtom(dpy, "_NET_WM_DESKTOP", False);
    net_supporting_wm_check = XInternAtom(dpy, "_NET_SUPPORTING_WM_CHECK", False);
}

static void initcolors(void) {
    XColor color;
    Colormap cmap = DefaultColormap(dpy, screen);
    XAllocNamedColor(dpy, cmap, NORM_BG, &color, &color);    col_norm_bg = color.pixel;
    XAllocNamedColor(dpy, cmap, NORM_OUTER_BORDER, &color, &color); col_norm_outer_border = color.pixel;
    XAllocNamedColor(dpy, cmap, NORM_INNER_BORDER, &color, &color); col_norm_inner_border = color.pixel;
    XAllocNamedColor(dpy, cmap, SEL_BG, &color, &color);     col_sel_bg = color.pixel;
    XAllocNamedColor(dpy, cmap, SEL_OUTER_BORDER, &color, &color); col_sel_outer_border = color.pixel;
    XAllocNamedColor(dpy, cmap, SEL_INNER_BORDER, &color, &color); col_sel_inner_border = color.pixel;
    XAllocNamedColor(dpy, cmap, URGENT_COLOR, &color, &color); col_urgent = color.pixel;
    XAllocNamedColor(dpy, cmap, TITLE_ACTIVE_BG, &color, &color);   col_title_active_bg = color.pixel;
    XAllocNamedColor(dpy, cmap, TITLE_ACTIVE_FG, &color, &color);   col_title_active_fg = color.pixel;
    XAllocNamedColor(dpy, cmap, TITLE_INACTIVE_BG, &color, &color); col_title_inactive_bg = color.pixel;
    XAllocNamedColor(dpy, cmap, TITLE_INACTIVE_FG, &color, &color); col_title_inactive_fg = color.pixel;
    XAllocNamedColor(dpy, cmap, MOVE_INDICATOR_COLOR, &color, &color); col_move_indicator = color.pixel;
}

static int ignorewindow(Window w) {
    XClassHint ch = { NULL, NULL };
    int ignore = 0;
    if (XGetClassHint(dpy, w, &ch)) {
        if (ch.res_name && strstr(ch.res_name, "sddm"))
            ignore = 1;
        else if (ch.res_class && strstr(ch.res_class, "sddm"))
            ignore = 1;
        if (ch.res_name) XFree(ch.res_name);
        if (ch.res_class) XFree(ch.res_class);
    }
    return ignore;
}

static void scan(void) {
    unsigned int i, num;
    Window d1, d2, *wins = NULL;
    XWindowAttributes wa;
    if (XQueryTree(dpy, root, &d1, &d2, &wins, &num)) {
        for (i = 0; i < num; i++) {
            if (!XGetWindowAttributes(dpy, wins[i], &wa) || wa.override_redirect
                || XGetTransientForHint(dpy, wins[i], &d1)) continue;
            if (ignorewindow(wins[i])) continue;
            if (wa.map_state == IsViewable || getstate(wins[i]) == IconicState)
                manage(wins[i], &wa);
        }
        for (i = 0; i < num; i++) {
            if (!XGetWindowAttributes(dpy, wins[i], &wa)) continue;
            if (ignorewindow(wins[i])) continue;
            if (XGetTransientForHint(dpy, wins[i], &d1)
                && (wa.map_state == IsViewable || getstate(wins[i]) == IconicState))
                manage(wins[i], &wa);
        }
        if (wins) XFree(wins);
    }
}

static void updateclientlist(void) {
    Client *c;
    int w;
    XDeleteProperty(dpy, root, XInternAtom(dpy, "_NET_CLIENT_LIST", False));
    for (w = 0; w < MAX_WORKSPACES; w++)
        for (c = ws_clients[w]; c; c = c->next)
            XChangeProperty(dpy, root, XInternAtom(dpy, "_NET_CLIENT_LIST", False),
                XA_WINDOW, 32, PropModeAppend, (unsigned char *)&(c->window), 1);
}

static void updatestatus(void) {
}

static int workspace_has_clients(int ws) {
    return ws_clients[ws] != NULL;
}

static void updateworkspaces(void) {
    int i, pos = 0, count = 0;
    char names[256] = "";
    int ws_map[MAX_WORKSPACES];
    Client *c;
    int w;

    for (i = 0; i < MAX_WORKSPACES; i++) {
        if (workspace_has_clients(i) || i == workspace) {
            ws_map[count] = i;
            names[pos++] = '0' + i;
            names[pos++] = '\0';
            count++;
        }
    }

    XChangeProperty(dpy, root, netatom[NetNumberOfDesktops], XA_CARDINAL, 32,
        PropModeReplace, (unsigned char *)&count, 1);
    XChangeProperty(dpy, root, netatom[NetDesktopNames], XInternAtom(dpy, "UTF8_STRING", False), 8,
        PropModeReplace, (unsigned char *)names, pos);

    {
        long cd = workspace;
        XChangeProperty(dpy, root, netatom[NetCurrentDesktop], XA_CARDINAL, 32,
            PropModeReplace, (unsigned char *)&cd, 1);
    }

    for (i = 0; i < count; i++) {
        for (w = 0; w < MAX_WORKSPACES; w++)
            for (c = ws_clients[w]; c; c = c->next)
                if (c->workspace == ws_map[i]) {
                    long desktop = ws_map[i];
                    XChangeProperty(dpy, c->window, netatom[NetWMDesktop], XA_CARDINAL, 32,
                        PropModeReplace, (unsigned char *)&desktop, 1);
                }
    }
}

static void setup(void) {
    XSetWindowAttributes wa;
    sigchld(0);
    signal(SIGUSR1, sigrekey);
    checkotherwm();
    screen = DefaultScreen(dpy);
    sw = DisplayWidth(dpy, screen);
    sh = DisplayHeight(dpy, screen);
    root = RootWindow(dpy, screen);
    initatoms();
    initcolors();
    wa.override_redirect = True;
    wa.background_pixel = col_move_indicator;
    wa.border_pixel = col_sel_outer_border;
    indicator_win = XCreateWindow(dpy, root, 0, 0, 1, 1, 2, CopyFromParent, InputOutput, CopyFromParent, CWOverrideRedirect | CWBackPixel | CWBorderPixel, &wa);
    font = XLoadQueryFont(dpy, "fixed");
    if (!font) die("mriya: cannot load font");
    gc = XCreateGC(dpy, root, 0, NULL);
    XSetFont(dpy, gc, font->fid);
    cursor_normal = XCreateFontCursor(dpy, XC_left_ptr);
    cursor_move = XCreateFontCursor(dpy, XC_fleur);
    cursor_resize = XCreateFontCursor(dpy, XC_sizing);
    updategeom();
    wa.cursor = cursor_normal;
    wa.event_mask = SubstructureRedirectMask|SubstructureNotifyMask|ButtonPressMask|PointerMotionMask
        |EnterWindowMask|LeaveWindowMask|StructureNotifyMask|PropertyChangeMask;
    XChangeWindowAttributes(dpy, root, CWEventMask|CWCursor, &wa);
    XSelectInput(dpy, root, wa.event_mask);
    updatenumlockmask();
    grabkeys();
    {
        unsigned int i, j;
        unsigned int modifiers[] = { 0, LockMask, numlockmask, numlockmask|LockMask };
        for (i = 0; i < LENGTH(buttons); i++)
            for (j = 0; j < LENGTH(modifiers); j++)
                XGrabButton(dpy, buttons[i].button,
                    buttons[i].mod | modifiers[j],
                    root, True, ButtonPressMask,
                    GrabModeAsync, GrabModeAsync, None, None);
    }
    Atom supported[] = {
        wmatom[WMProtocols], wmatom[WMDelete], wmatom[WMState], wmatom[WMTakeFocus],
        netatom[NetWMWindowType], netatom[NetWMWindowTypeDock], netatom[NetWMWindowTypeDialog],
        netatom[NetWMWindowTypeToolbar], netatom[NetWMWindowTypeMenu], netatom[NetWMWindowTypeSplash],
        netatom[NetWMWindowTypeUtility], netatom[NetWMWindowTypeNotification],
        netatom[NetWMState], netatom[NetWMStateFullScreen],
        netatom[NetWMStrutPartial], netatom[NetWMStrut],
        netatom[NetActiveWindow],
        netatom[NetNumberOfDesktops], netatom[NetDesktopNames], netatom[NetCurrentDesktop], netatom[NetWMDesktop],
    };
    XChangeProperty(dpy, root, XInternAtom(dpy, "_NET_SUPPORTED", False), XA_ATOM, 32,
        PropModeReplace, (unsigned char *)supported, LENGTH(supported));
    wmcheckwin = XCreateSimpleWindow(dpy, root, 0, 0, 1, 1, 0, 0, 0);
    XChangeProperty(dpy, wmcheckwin, net_supporting_wm_check, XA_WINDOW, 32,
        PropModeReplace, (unsigned char *)&wmcheckwin, 1);
    XChangeProperty(dpy, wmcheckwin, XInternAtom(dpy, "_NET_WM_NAME", False), XInternAtom(dpy, "UTF8_STRING", False), 8,
        PropModeReplace, (unsigned char *)"mriyawm", 7);
    XChangeProperty(dpy, root, net_supporting_wm_check, XA_WINDOW, 32,
        PropModeReplace, (unsigned char *)&wmcheckwin, 1);
    XDeleteProperty(dpy, root, XInternAtom(dpy, "_NET_CLIENT_LIST", False));
    XDeleteProperty(dpy, root, XInternAtom(dpy, "_NET_CLIENT_LIST_STACKING", False));
    scan();
    showhide();
    XSync(dpy, False);
    { XEvent ev; while (XCheckTypedEvent(dpy, UnmapNotify, &ev)); }
    autostart();
    updateworkspaces();
}

static void run(void) {
    XEvent ev;
    while (running && !XNextEvent(dpy, &ev)) {
        XUngrabKeyboard(dpy, CurrentTime);
        if (need_rekey) {
            need_rekey = 0;
            updatenumlockmask();
            grabkeys();
        }
        if (handler[ev.type])
            handler[ev.type](&ev);
    }
}

static void cleanup(void) {
    Monitor *m;
    Client *c, *tmp;
    {
        int w;
        for (w = 0; w < MAX_WORKSPACES; w++) {
            c = ws_clients[w];
            while (c) {
                tmp = c->next;
                unmanage(c, 0);
                c = tmp;
            }
        }
    }
    (void)m;
    while (mons) {
        m = mons;
        mons = mons->next;
        free(m);
    }
    XUngrabKey(dpy, AnyKey, AnyModifier, root);
    XFreeCursor(dpy, cursor_normal);
    XFreeCursor(dpy, cursor_move);
    XFreeCursor(dpy, cursor_resize);
    XFreeFont(dpy, font);
    XFreeGC(dpy, gc);
    XDestroyWindow(dpy, wmcheckwin);
    if (indicator_win != None) XDestroyWindow(dpy, indicator_win);
    XSetInputFocus(dpy, PointerRoot, RevertToPointerRoot, CurrentTime);
    XCloseDisplay(dpy);
}

static void quit(const char *arg) {
    running = 0;
}

static void restartwm(const char *arg) {
    restart = 1;
    running = 0;
}

static void focusmon(const char *arg) {
    Monitor *m;
    if (!mons->next) return;
    m = arg[0] == '-' ? selmon->prev : selmon->next;
    if (!m) return;
    selmon = m;
    focus(NULL);
    restack_all();
}

int main(int argc, char *argv[]) {
    if (!(dpy = XOpenDisplay(NULL))) die("mriya: cannot open display");
    setup();
    run();
    cleanup();
    if (restart) {
        execvp(argv[0], argv);
        die("mriya: failed to restart");
    }
    return 0;
}
