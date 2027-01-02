// SPDX-License-Identifier: GPL-3.0-or-later
// LD_PRELOAD alias for HQPlayer: present the snd-aloop loopback card under a
// clear PureCore name without patching the kernel driver.
//
// Card id is set to PureCoreBridge via modprobe; the kernel snd-aloop driver
// still reports its fixed shortname "Loopback"/"Loopback PCM".  This shim
// rewrites only ALSA name getters in the host process:
//   card: "Loopback"      -> "PureCore"
//   pcm:  "Loopback PCM"  -> "Bridge" / "Bridge #2"
#include <alsa/asoundlib.h>
#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>

static const char *card_short(void) { return "PureCore"; }
static const char *card_long(void) { return "PureCore Bridge"; }

int snd_card_get_name(int card, char **name)
{
    static int (*real)(int, char **);
    if (!real)
        real = dlsym(RTLD_NEXT, "snd_card_get_name");
    int r = real(card, name);
    if (r == 0 && name && *name && strcmp(*name, "Loopback") == 0) {
        char *alias = strdup(card_short());
        if (alias) {
            free(*name);
            *name = alias;
        }
    }
    return r;
}

int snd_card_get_longname(int card, char **name)
{
    static int (*real)(int, char **);
    if (!real)
        real = dlsym(RTLD_NEXT, "snd_card_get_longname");
    int r = real(card, name);
    if (r == 0 && name && *name && strcmp(*name, "Loopback 1") == 0) {
        char *alias = strdup(card_long());
        if (alias) {
            free(*name);
            *name = alias;
        }
    }
    return r;
}

const char *snd_ctl_card_info_get_name(const snd_ctl_card_info_t *obj)
{
    static const char *(*real)(const snd_ctl_card_info_t *);
    if (!real)
        real = dlsym(RTLD_NEXT, "snd_ctl_card_info_get_name");
    const char *v = real(obj);
    if (v && strcmp(v, "Loopback") == 0)
        return card_short();
    return v;
}

const char *snd_ctl_card_info_get_longname(const snd_ctl_card_info_t *obj)
{
    static const char *(*real)(const snd_ctl_card_info_t *);
    if (!real)
        real = dlsym(RTLD_NEXT, "snd_ctl_card_info_get_longname");
    const char *v = real(obj);
    if (v && (strcmp(v, "Loopback 1") == 0 || strcmp(v, "Loopback") == 0))
        return card_long();
    return v;
}

static int pcm_dev(const snd_pcm_info_t *obj)
{
    static int (*real)(const snd_pcm_info_t *);
    if (!real)
        real = dlsym(RTLD_NEXT, "snd_pcm_info_get_device");
    return real ? real(obj) : 0;
}

const char *snd_pcm_info_get_name(const snd_pcm_info_t *obj)
{
    static const char *(*real)(const snd_pcm_info_t *);
    if (!real)
        real = dlsym(RTLD_NEXT, "snd_pcm_info_get_name");
    const char *v = real(obj);
    if (v && strcmp(v, "Loopback PCM") == 0)
        return pcm_dev(obj) == 0 ? "Bridge" : "Bridge #2";
    return v;
}

const char *snd_pcm_info_get_id(const snd_pcm_info_t *obj)
{
    static const char *(*real)(const snd_pcm_info_t *);
    if (!real)
        real = dlsym(RTLD_NEXT, "snd_pcm_info_get_id");
    const char *v = real(obj);
    if (v && strcmp(v, "Loopback PCM") == 0)
        return pcm_dev(obj) == 0 ? "Bridge" : "Bridge #2";
    return v;
}
