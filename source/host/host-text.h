#ifndef HOST_TEXT_H
#define HOST_TEXT_H
#include <stdio.h>
#include "host-png.h"

void HostTextReload(void);
const char *HostText(const char *key, const char *fallback);
const char *HostTextResolve(const char *text, const char *fallback);
const char *HostTextFormat(const char *key, const char *fallback);
const char *HostLocalizedAssetPath(const char *root, const char *path, char *out, size_t room);
const char *HostLocalizedFontPath(const char *file, char *out, size_t room);
int HostInterfacePngInfo(const char *path, HostPngInfo *info);
int HostInterfacePngDecode(const char *path, int format, unsigned char *out, size_t room, HostPngInfo *info);
int HostLoadMenuTexture(const char *name, unsigned char *out, unsigned width, unsigned height,
                        int native_indices, const unsigned char palette[768]);
void HostApplyNativeText(FILE *catalogue);
FILE *HostOpenTextCatalogue(const char *folder);
FILE *HostOpenVoiceCatalogue(const char *root, const char *voice);
void HostWriteTextEntry(FILE *file, const char *key, const char *text, unsigned limit);
void HostCloseTextCatalogue(FILE *file);
void HostExportQuote(FILE *file, const char *key, const unsigned char *record, unsigned room);

typedef struct HostTextPack HostTextPack;
HostTextPack *HostTextPackRead(const char *folder);
HostTextPack *HostTextPackReadLanguage(const char *folder, const char *language);
const char *HostTextPackFind(const HostTextPack *pack, const char *key);
const char *HostTextPackResolve(const HostTextPack *pack, const char *text, const char *fallback);
const char *HostVoiceCue(const HostTextPack *pack, const char *archive, unsigned cue);
void HostEncodeVoiceSubtitle(unsigned char *out, unsigned room, const char *text);
void HostTextPackFree(HostTextPack *pack);

#endif
