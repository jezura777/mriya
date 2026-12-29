#ifndef CONFIG_H
#define CONFIG_H

// double border settings
#define OUTER_BORDER_WIDTH 2
#define INNER_BORDER_WIDTH 0
#define BORDER_WIDTH (OUTER_BORDER_WIDTH + INNER_BORDER_WIDTH)

// gap and snap settings
#define INNER_GAP 30
#define OUTER_GAP 50-(17*2)
#define SNAP 32

// colors
#define SEL_BG "#0f1110"
#define SEL_OUTER_BORDER "#09019b"
#define SEL_INNER_BORDER "#09019b"
#define NORM_BG "#9d8a75"
#define NORM_OUTER_BORDER "#dad0c7"
#define NORM_INNER_BORDER "#dad0c7"
#define URGENT_COLOR "#dd5588"

// titlebar colors
#define TITLE_ACTIVE_BG   SEL_BG
#define TITLE_ACTIVE_FG   "#ffffff"
#define TITLE_INACTIVE_BG NORM_BG
#define TITLE_INACTIVE_FG NORM_OUTER_BORDER

// titlebar toggles
#define SHOW_TITLEBAR 0
#define SHOW_TITLE   0
#define SHOW_BUTTONS 0

// modifier key
#define MODKEY Mod4Mask

#define MOUSEMASK (ButtonPressMask|ButtonReleaseMask|PointerMotionMask)

// programs
#define TERM "st"
#define DMENU "dmenu_run"
#define BROWSER "librewolf"

// audio and brightness commands
#define VOL_UP    "amixer -q set Master 5%+"
#define VOL_DOWN  "amixer -q set Master 5%-"
#define VOL_MUTE  "amixer -q set Master toggle"
#define BRI_UP    "brightnessctl -q set +5%"
#define BRI_DOWN  "brightnessctl -q set 5%-"

#define SCROLL_WHEEL_WS 1

// 1 = focus follows mouse hover (EnterNotify); 0 = hover never focuses,
//     focus only via keyboard or by clicking a window that is not focused
#define FOCUS_ON_MOUSE_HOVER 0

// autostart commands
static const char *autostart_cmds[] = {
    "mriya-bar.sh",
    "xrandr --output HDMI-A-0 --right-of DisplayPort-0 --primary --auto",
    "setxkbmap -layout us,cz -variant ,qwerty -option grp:shifts_toggle",
    "xrdb -merge ~/.Xresources",
    "dunst &",
    "wal -R",
};

#define AUTOSTART_LEN (sizeof autostart_cmds / sizeof autostart_cmds[0])

// window rules
static const Rule rules[] = {
    { "Gimp", NULL, NULL, 0, 1, -1 },
    { "Firefox", NULL, NULL, 1 << 8, 0, -1 },
    { "St", NULL, NULL, 0, 0, -1 },
};

// tag keybind generator
#define TAGKEYS(KEY,TAG) \
    { MODKEY, KEY, view, #TAG }, \
    { MODKEY|ControlMask, KEY, toggleview, #TAG }, \
    { MODKEY|ShiftMask, KEY, tag, #TAG }, \
    { MODKEY|ControlMask|ShiftMask, KEY, toggletag, #TAG },

// keybind shorthand
#define KEY(MOD, KEY, FUNC, ARG) { MOD, KEY, FUNC, ARG },

// forward declarations for keybind callbacks
static void spawn(const char *arg);
static void killclient(const char *arg);
static void quit(const char *arg);
static void focusmon(const char *arg);
static void tagmon(const char *arg);
static void focusleft(const char *arg);
static void focusright(const char *arg);
static void setgaps(const char *arg);
static void zoom(const char *arg);
static void togglefloating(const char *arg);
static void togglemaximize(const char *arg);
static void restartwm(const char *arg);
static void togglefullscreen(const char *arg);
static void view(const char *arg);
static void toggleview(const char *arg);
static void tag(const char *arg);
static void toggletag(const char *arg);
static void ws_up(const char *arg);
static void ws_down(const char *arg);
static void movemouse(const char *arg);
static void resizemouse(const char *arg);
// keybindings
static Key keys[] = {
    // launch programs
    KEY(MODKEY, XK_Return, spawn, TERM)
    KEY(MODKEY, XK_s, spawn, BROWSER)
    KEY(MODKEY, XK_d, spawn, DMENU)
    // close and quit
    KEY(MODKEY, XK_q, killclient, NULL)
    KEY(MODKEY|ShiftMask, XK_e, quit, NULL)
    KEY(MODKEY|ShiftMask, XK_r, restartwm, NULL)
    // focus navigation (vim style hjkl)
    KEY(MODKEY, XK_h, focusleft, NULL)
    KEY(MODKEY, XK_l, focusright, NULL)
    KEY(MODKEY, XK_bracketleft, focusmon, "-")
    KEY(MODKEY, XK_bracketright, focusmon, "+")
    KEY(MODKEY|ShiftMask, XK_bracketleft, tagmon, "-")
    KEY(MODKEY|ShiftMask, XK_bracketright, tagmon, "+")
    //KEY(MODKEY, XK_Left, focusleft, NULL)
    //KEY(MODKEY, XK_Right, focusright, NULL)
    // workspace navigation
    KEY(MODKEY, XK_j, ws_down, NULL)
    KEY(MODKEY, XK_k, ws_up, NULL)
    //KEY(MODKEY, XK_Up, ws_up, NULL)
    //KEY(MODKEY, XK_Down, ws_down, NULL)
    // gap controls
    KEY(MODKEY|ShiftMask, XK_j, setgaps, "-2")
    KEY(MODKEY|ShiftMask, XK_k, setgaps, "+2")
    KEY(MODKEY|ControlMask, XK_j, setgaps, "0")
    // window state
    KEY(MODKEY, XK_z, zoom, NULL)
    KEY(MODKEY|ShiftMask, XK_space, togglefloating, NULL)
    KEY(MODKEY, XK_f, togglemaximize, NULL)
    KEY(MODKEY|ShiftMask, XK_f, togglefullscreen, NULL)
    // tab to cycle workspaces
    KEY(MODKEY, XK_Tab, view, NULL)
    // media keys
    KEY(0, XF86XK_AudioMute, spawn, VOL_MUTE)
    KEY(0, XF86XK_AudioLowerVolume, spawn, VOL_DOWN)
    KEY(0, XF86XK_AudioRaiseVolume, spawn, VOL_UP)
    KEY(0, XF86XK_MonBrightnessDown, spawn, BRI_DOWN)
    KEY(0, XF86XK_MonBrightnessUp, spawn, BRI_UP)
    // workspace tag keys
    TAGKEYS(XK_1, 0)
    TAGKEYS(XK_2, 1)
    TAGKEYS(XK_3, 2)
    TAGKEYS(XK_4, 3)
    TAGKEYS(XK_5, 4)
    TAGKEYS(XK_6, 5)
    TAGKEYS(XK_7, 6)
    TAGKEYS(XK_8, 7)
    TAGKEYS(XK_9, 8)
};

// mouse bindings
static Button buttons[] = {
    { MODKEY, Button1, movemouse, NULL },
    { MODKEY, Button3, resizemouse, NULL },
};

// new window width, as a percentage of the primary monitor's usable width
// (100 = whole screen, 50 = half the screen)
#define NEW_WINDOW_WIDTH_PERCENT 100

// misc settings
#define INSERT_END 1

#define STRIP_ALIGN 0

#define SHOW_MOVE_INDICATOR 1
#define MOVE_INDICATOR_COLOR "#557799"

#endif
