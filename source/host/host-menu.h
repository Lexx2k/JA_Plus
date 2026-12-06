#ifndef HOST_MENU_H
#define HOST_MENU_H

/* The main menu's loose art (sky.png, labels.png in JA_MENU_ART_DIR), fed to the original menu. */
void HostMenuLoad(const char *path);
int HostMenuVisible(void);
void HostMenuBegin(unsigned char *background);
void HostMenuHide(void);

#endif
