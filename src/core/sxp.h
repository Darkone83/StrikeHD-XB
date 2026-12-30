/* Strike packages v1. Wire format uses bytes only, independent of host ABI. */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
enum { SP_DESERT=0, SP_JUNGLE, SP_URBAN, SP_COUNT, SP_HEADER=64,
       SP_PAGE=32768, SP_MAX=2097152 };
typedef struct {
    const char *name;
    const char *file;
    const char *sha1;
    unsigned size;
} SpGame;
extern const SpGame sp_games[SP_COUNT];
typedef int (*SpRead)(void *context, unsigned char *dst, unsigned n);
int sp_identify(const unsigned char *image, unsigned size);
void sp_header(unsigned game, unsigned total, unsigned char *header);
int sp_check(unsigned game, unsigned total, const unsigned char *header);
/* Reads from the start of the package. The caller checks the decoded hash
 * with sp_identify before running a single instruction. One loader at a time. */
int sp_unpack(unsigned game, unsigned total, SpRead readBytes, void *context,
              unsigned char *image, unsigned capacity);
#ifdef __cplusplus
}
#endif
