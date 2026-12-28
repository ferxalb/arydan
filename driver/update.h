#ifndef ERYDAN_DRIVER_UPDATE_H
#define ERYDAN_DRIVER_UPDATE_H
/* `ery update`: replaces this installation with a signed release. It is the one
   command that fetches something, and only when it is given. */
int update(int argc, char **argv);
/* What `ery doctor` says of it. Nothing is fetched. */
void describe_updates(void);
#endif
