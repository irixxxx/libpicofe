#ifndef IN_3DS_H
#define IN_3DS_H

struct in_default_bind;

void in_3ds_init(const struct in_default_bind *defbinds);

// called on every input poll, returns 0 if the app should quit
extern int (*in_3ds_poll_cb)(void);

#endif
