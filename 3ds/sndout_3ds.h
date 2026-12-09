#ifndef LIBPICOFE_SNDOUT_3DS_H
#define LIBPICOFE_SNDOUT_3DS_H

int  sndout_3ds_init(void);
void sndout_3ds_exit(void);
int  sndout_3ds_start(int rate, int stereo);
void sndout_3ds_stop(void);
void sndout_3ds_wait(void);
int  sndout_3ds_write_nb(const void *data, int bytes);

// not in struct sndout_driver, for users with their own driver layer
int  sndout_3ds_busy(void);

#endif
