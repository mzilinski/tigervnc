/* Compatibility shim for Nettle 4.x
 *
 * Nettle 4 removed the explicit length argument from the *_digest()
 * functions and from EAX_DIGEST(); they now always output the full
 * digest. TigerVNC still uses the Nettle 3 calling convention, partly
 * with truncated output (e.g. 16 bytes of a SHA-1 digest), so map the
 * old convention onto the new API here.
 *
 * Include this header after all <nettle/...> headers.
 */

#ifndef __CORE_NETTLE_COMPAT_H__
#define __CORE_NETTLE_COMPAT_H__

#include <string.h>
#include <nettle/version.h>

#if NETTLE_VERSION_MAJOR >= 4

#ifdef NETTLE_MD5_H_INCLUDED
static inline void tvnc_md5_digest(struct md5_ctx* ctx, size_t len,
                                   uint8_t* out)
{
  uint8_t full[MD5_DIGEST_SIZE];
  nettle_md5_digest(ctx, full);
  memcpy(out, full, len < sizeof(full) ? len : sizeof(full));
}
#undef md5_digest
#define md5_digest tvnc_md5_digest
#endif

#ifdef NETTLE_SHA1_H_INCLUDED
static inline void tvnc_sha1_digest(struct sha1_ctx* ctx, size_t len,
                                    uint8_t* out)
{
  uint8_t full[SHA1_DIGEST_SIZE];
  nettle_sha1_digest(ctx, full);
  memcpy(out, full, len < sizeof(full) ? len : sizeof(full));
}
#undef sha1_digest
#define sha1_digest tvnc_sha1_digest
#endif

#ifdef NETTLE_SHA2_H_INCLUDED
static inline void tvnc_sha256_digest(struct sha256_ctx* ctx, size_t len,
                                      uint8_t* out)
{
  uint8_t full[SHA256_DIGEST_SIZE];
  nettle_sha256_digest(ctx, full);
  memcpy(out, full, len < sizeof(full) ? len : sizeof(full));
}
#undef sha256_digest
#define sha256_digest tvnc_sha256_digest
#endif

#ifdef NETTLE_EAX_H_INCLUDED
// EAX always produces a 16 byte tag, which is all TigerVNC uses
#define TVNC_EAX_DIGEST(ctx, encrypt, length, digest) \
  EAX_DIGEST(ctx, encrypt, digest)
#else
#define TVNC_EAX_DIGEST EAX_DIGEST
#endif

#else /* Nettle 3 */

#define TVNC_EAX_DIGEST EAX_DIGEST

#endif

#endif
