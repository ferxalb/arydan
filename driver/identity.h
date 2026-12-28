#ifndef ERYDAN_DRIVER_IDENTITY_H
#define ERYDAN_DRIVER_IDENTITY_H
/* What this build is and whom it trusts. A test links another identity.c with
   everything else as it is. */
extern const char erydan_version[]; /* as in 1.2.3 */
/* The public keys of releases with a space after each, or nothing. They come
   from tooling/release.pub. */
extern const char release_keys[];
/* Where releases are, without a scheme: it is always https. */
extern const char release_origin[];
/* The program that fetches from there. */
extern const char release_fetcher[];
#endif
