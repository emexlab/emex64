/*
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * Copyright (C) 2026 emexlab
 *
 * This file is part of emex64.
 *
 * emex64 is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * emex64 is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with emex64. If not, see <https://www.gnu.org/licenses/>.
 */

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <pthread.h>
#include <EmexToolchain/Support/diagnostic/log.h>
#include <EmexToolchain/Support/parser.h>
#include <EmexToolchain/ETVirtualMachine/E64Machine.h>
#include <EmexToolchain/ETVirtualMachine/E64Memory.h>
#include <EmexToolchain/ETVirtualMachine/E64MMIOBus.h>
#include <EmexToolchain/ETVirtualMachine/E64MMIORegion.h>
#include <EmexToolchain/ETVirtualMachine/device/internal/E64SysCfg.h>
#include <EmexToolchain/ETVirtualMachine/device/base.h>
#include <errno.h>
#include <stdbool.h>
#include <sys/stat.h>
#include <stdint.h>
#include <EmexToolchain/Support/ETPersistentStore.h>
#include <curl/curl.h>

#define EMEX64VM_STRINGIFY_IMPL(value) #value
#define EMEX64VM_STRINGIFY(value) EMEX64VM_STRINGIFY_IMPL(value)

#define EMEX64VM_CHIP_IDENTIFIER "e64" EMEX64VM_STRINGIFY(E64VM_CPU_MODEL)

#define EMEX64VM_BOOTROM_SERVER "https://gs.emexlabs.org/roms/"
#define EMEX64VM_BOOTROM_FILENAME "securerom.img"
#define EMEX64VM_BOOTROM_MAX_SIZE 0x40000ULL

typedef struct emex64vm_download {
    FILE *file;
    size_t written;
} emex64vm_download_t;

static Boolean emex64vm_create_directory(const char *path)
{
    if(mkdir(path, 0700) == 0)
    {
        return true;
    }

    if(errno != EEXIST)
    {
        diag_error(NULL, "failed to create directory '%s': %s", path, strerror(errno));
        return false;
    }

    struct stat status;

    return stat(path, &status) == 0 && S_ISDIR(status.st_mode);
}

static Boolean emex64vm_migrate_nvram(const char *path)
{
    if(path == NULL || path[0] == '\0')
    {
        errno = EINVAL;
        return false;
    }

    struct stat status;
    if(lstat(path, &status) != 0)
    {
        return errno == ENOENT;
    }

    if(S_ISDIR(status.st_mode))
    {
        return true;
    }

    if(!S_ISREG(status.st_mode))
    {
        errno = EINVAL;
        return false;
    }

    const size_t suffixLength = sizeof(".migration.XXXXXX/nvram");
    if(strlen(path) > SIZE_MAX - suffixLength)
    {
        errno = ENAMETOOLONG;
        return false;
    }

    size_t length = strlen(path) + suffixLength;
    char *temporaryPath = malloc(length);
    char *backupPath = malloc(length);
    if(temporaryPath == NULL || backupPath == NULL)
    {
        free(temporaryPath);
        free(backupPath);
        errno = ENOMEM;
        return false;
    }

    snprintf(temporaryPath, length, "%s.migration.XXXXXX", path);
    if(mkdtemp(temporaryPath) == NULL)
    {
        goto fail;
    }

    snprintf(backupPath, length, "%s/nvram", temporaryPath);

    fprintf(stderr, "Migrating legacy NVRAM '%s' (staging: '%s')\n", path, backupPath);
    if(rename(path, backupPath) != 0)
    {
        int saved_errno = errno;
        rmdir(temporaryPath);
        errno = saved_errno;
        goto fail;
    }

    if(rename(temporaryPath, path) != 0)
    {
        int saved_errno = errno;
        if(link(backupPath, path) == 0 && unlink(backupPath) == 0)
        {
            rmdir(temporaryPath);
        }
        else
        {
            fprintf(stderr, "NVRAM recovery copy preserved at '%s'\n", backupPath);
        }

        errno = saved_errno;
        goto fail;
    }

    fprintf(stderr, "Migrated NVRAM to '%s/nvram'\n", path);
    free(temporaryPath);
    free(backupPath);
    return true;

fail:
    {
        int saved_errno = errno;
        free(temporaryPath);
        free(backupPath);
        errno = saved_errno;
        return false;
    }
}

static Boolean emex64vm_bootrom_is_valid(const char *path)
{
    struct stat status;
    if(stat(path, &status) != 0)
    {
        return false;
    }
    return S_ISREG(status.st_mode) && status.st_size > 0 && (UInt64)status.st_size <= EMEX64VM_BOOTROM_MAX_SIZE && access(path, R_OK) == 0;
}

static size_t emex64vm_bootrom_write(void *data,
                                    size_t size,
                                    size_t count,
                                    void *context)
{
    emex64vm_download_t *download = context;

    if(size != 0 && count > SIZE_MAX / size)
    {
        return 0;
    }

    size_t length = size * count;

    if(length > EMEX64VM_BOOTROM_MAX_SIZE - download->written)
    {
        return 0;
    }

    size_t written = fwrite(data, 1, length, download->file);

    download->written += written;

    return written;
}

static Boolean emex64vm_bootrom_download(const char *url,
                                        const char *path)
{
    size_t temporaryLength = strlen(path) + sizeof(".tmp.XXXXXX");

    char *temporaryPath = malloc(temporaryLength);
    if(temporaryPath == NULL)
    {
        return false;
    }

    snprintf(temporaryPath, temporaryLength, "%s.tmp.XXXXXX", path);

    int descriptor = mkstemp(temporaryPath);
    if(descriptor < 0)
    {
        diag_error(NULL, "failed to create temporary SecureROM file");

        free(temporaryPath);
        return false;
    }

    FILE *file = fdopen(descriptor, "wb");
    if(file == NULL)
    {
        close(descriptor);
        unlink(temporaryPath);
        free(temporaryPath);
        return false;
    }

    CURL *curl = curl_easy_init();
    if(curl == NULL)
    {
        fclose(file);
        unlink(temporaryPath);
        free(temporaryPath);
        return false;
    }

    emex64vm_download_t download = {
        .file = file,
        .written = 0
    };

    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, emex64vm_bootrom_write);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &download);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXFILESIZE_LARGE, (curl_off_t)EMEX64VM_BOOTROM_MAX_SIZE);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "emex64vm");

    CURLcode result = curl_easy_perform(curl);

    long responseCode = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &responseCode);
    curl_easy_cleanup(curl);

    Boolean success = result == CURLE_OK && responseCode == 200 && download.written > 0;
    if(fclose(file) != 0)
    {
        success = false;
    }

    if(!success)
    {
        diag_error(NULL, "SecureROM download failed: %s (HTTP %ld)", curl_easy_strerror(result), responseCode);
    }
    else if(rename(temporaryPath, path) != 0)
    {
        diag_error(NULL, "failed to cache SecureROM: %s", strerror(errno));
        success = false;
    }

    if(!success)
    {
        unlink(temporaryPath);
    }

    free(temporaryPath);

    return success;
}

static char *emex64vm_bootrom_resolve(void)
{
    const char *home = getenv("HOME");
    if(home == NULL || home[0] == '\0')
    {
        diag_error(NULL, "HOME environment variable is not set");
        return NULL;
    }

    size_t pathLength = strlen(home) + sizeof("/.emex64vm/rom/" EMEX64VM_CHIP_IDENTIFIER "/" EMEX64VM_BOOTROM_FILENAME);
    char *path = malloc(pathLength);
    if(path == NULL)
    {
        return NULL;
    }

    snprintf(path, pathLength, "%s/.emex64vm", home);
    if(!emex64vm_create_directory(path))
    {
        free(path);
        return NULL;
    }

    snprintf(path, pathLength, "%s/.emex64vm/rom", home);
    if(!emex64vm_create_directory(path))
    {
        free(path);
        return NULL;
    }

    snprintf(path, pathLength, "%s/.emex64vm/rom/%s", home, EMEX64VM_CHIP_IDENTIFIER);
    if(!emex64vm_create_directory(path))
    {
        free(path);
        return NULL;
    }

    snprintf(path, pathLength, "%s/.emex64vm/rom/%s/%s", home, EMEX64VM_CHIP_IDENTIFIER, EMEX64VM_BOOTROM_FILENAME);
    if(emex64vm_bootrom_is_valid(path))
    {
        fprintf(stderr, "Using cached SecureROM for %s\n", EMEX64VM_CHIP_IDENTIFIER);
        return path;
    }

    const char *url = EMEX64VM_BOOTROM_SERVER EMEX64VM_CHIP_IDENTIFIER ".bin";
    fprintf(stderr, "Downloading SecureROM for %s...\n", EMEX64VM_CHIP_IDENTIFIER);
    if(curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
    {
        diag_error(NULL, "failed to initialize libcurl");
        free(path);
        return NULL;
    }

    Boolean success = emex64vm_bootrom_download(url, path);
    curl_global_cleanup();
    if(!success)
    {
        free(path);
        return NULL;
    }

    fprintf(stderr, "SecureROM saved to %s\n", path);
    return path;
}

static char *emex64vm_legacy_nvram_resolve(const char *firmwarePath,
                                           Boolean usingDefaultBootrom)
{
    const char *base = firmwarePath;
    const char *suffix = ".nvram";
    if(usingDefaultBootrom)
    {
        base = getenv("HOME");
        suffix = "/.emex64vm/rom.nvram";
    }

    if(base == NULL || base[0] == '\0')
    {
        errno = EINVAL;
        return NULL;
    }

    size_t baseLength = strlen(base);
    size_t suffixLength = strlen(suffix) + 1;
    if(baseLength > SIZE_MAX - suffixLength)
    {
        errno = ENAMETOOLONG;
        return NULL;
    }

    size_t length = baseLength + suffixLength;
    char *path = malloc(length);
    if(path != NULL)
    {
        snprintf(path, length, "%s%s", base, suffix);
    }

    return path;
}

SInt32 main(SInt32 argc, char *argv[])
{
    const char *firmware_image_path = NULL;
    const char *persistent_store_path = NULL;
    Boolean legacy_nvram_path = false;

    E64MachineOptions machineOptions = E64MachineOptionsDefault;
    E64MachineSupport machineSupport = E64MachineSupportCurrent;

    /* TODO: we need a driver for the VM later */
    /* parse arguments */
    for(SInt32 i = 1; i < argc; i++)
    {
        if(strcmp(argv[i], "--help") == 0)
        {
            fprintf(stderr, "Usage: %s [options]\n", argv[0]);
            fprintf(stderr, "\n");
            fprintf(stderr, "Options:\n");
            fprintf(stderr, "  --help                 Shows this help menu.\n");
            fprintf(stderr, "  --ecid <value>         Sets the unique chip identifier of this machine.\n");
            fprintf(stderr, "  --bootrom <image path> Sets the AP MaskROM image path that will be loaded and\n");
            fprintf(stderr, "                         executed by the VM's Application Processor(AP),\n");
            fprintf(stderr, "                         if omitted, the default SecureROM is automatically\n");
            fprintf(stderr, "                         downloaded and cached in ~/.emex64vm/rom/.\n");
            /*
             * coming soon:
             *
             * fprintf(stderr, "  --seprom <image path>  Sets the SEP MaskROM image path that will be loaded and\n");
             * fprintf(stderr, "                         executed by the Secure Enclave Processor(SEP).\n");
             */
            fprintf(stderr, "  --persistent-store <path>\n");
            fprintf(stderr, "                         Directory for persistent MMIO device state.\n");
            fprintf(stderr, "                         Default: <bootrom path>.nvram, or\n");
            fprintf(stderr, "                         ~/.emex64vm/rom.nvram for the default SecureROM.\n");
            fprintf(stderr, "                         Existing legacy NVRAM files are migrated automatically.\n");
            fprintf(stderr, "  -m:[kb|mb|gb] <size>   Providing memory size, this size will later be allocated\n");
            fprintf(stderr, "                         for the machine.\n");
            fprintf(stderr, "  --sata <image path>    Attaches a disk image to the next free port of the SATA\n");
            fprintf(stderr, "                         host controller on PCIe (up to %d disks).\n", E64_MACHINE_MAX_SATA_DISKS);
            fprintf(stderr, "  --sata:ro <image path> Same as --sata, but the disk is read only.\n");
            fprintf(stderr, "  --nvme <image path>    Gives the machine NAND storage with this image, behind\n");
            fprintf(stderr, "                         the NVMe storage controller on PCIe (up to %d, each a\n", E64_MACHINE_MAX_NVME_DISKS);
            fprintf(stderr, "                         namespace of the controller).\n");
            fprintf(stderr, "  --nvme:ro <image path> Same as --nvme, but the NAND is read only.\n");
            fprintf(stderr, "  --usb <image path>     Plugs a USB flash drive with this disk image into the\n");
            fprintf(stderr, "                         next free port of the USB host controller on PCIe\n");
            fprintf(stderr, "                         (up to %d drives).\n", E64_MACHINE_MAX_USB_DISKS);
            fprintf(stderr, "  --usb:ro <image path>  Same as --usb, but the drive is write protected.\n");
            fprintf(stderr, "  --sound [on|off]       The sound card, a Sound Blaster 16 on PCIe (default: on).\n");
            fprintf(stderr, "  --sound:wav <file>     What the sound card plays goes into this WAV file\n");
            fprintf(stderr, "                         instead of the host's sound output.\n");
            fprintf(stderr, "  --cores <n>            Number of cores, 1 to 16 (default 4); all but the first\n");
            fprintf(stderr, "                         wait for a STARTUP IPI from their Local APIC.\n");
            fprintf(stderr, "  --keyboard [off|8042]  Sets up keyboard, when 8042 chip mode is used the display\n");
            fprintf(stderr, "                         is required.\n");
            fprintf(stderr, "  --mouse [off|8042]     Sets up mouse, when 8042 chip mode is used the display\n");
            fprintf(stderr, "                         is required.\n");
            if(machineSupport.network)
            {
                fprintf(stderr, "  --net user             Plugs in the network controller: user mode NAT to the\n");
                fprintf(stderr, "                         host's network (the guest is 10.0.2.15). Without --net:fwd\n");
                fprintf(stderr, "                         the host's localhost:2222 goes to the guest's SSH (22).\n");
                fprintf(stderr, "  --net:fwd [udp:]<host port>:<guest port>\n");
                fprintf(stderr, "                         Forwards a port on the host's localhost to the guest.\n");
            }
            fprintf(stderr, "\n");
            if(machineSupport.display)
            {
                fprintf(stderr, "  --display [on|off|required]\n");
                fprintf(stderr, "                         Sets up the display, if it is required, but not available\n");
                fprintf(stderr, "                         on a certain distribution it will error.\n");
                fprintf(stderr, "  --display:resolution <height> <width>\n");
                fprintf(stderr, "                         Sets the display resolution.\n");
            }
            fprintf(stderr, "\n");
            return 1;
        }
        else if(strcmp(argv[i], "--ecid") == 0 && i + 1 < argc)
        {
            parser_return_t pr = parse_value_from_string(argv[++i]);
            if(pr.type == emexParserValueTypeNumber)
            {
                machineOptions.ecid = pr.value;
            }
            else
            {
                diag_error(NULL, "illegal value type used\n", argv[i]);
                return 1;
            }
        }
        else if((strcmp(argv[i], "-f") == 0 && i + 1 < argc) ||
                (strcmp(argv[i], "--bootrom") == 0 && i + 1 < argc))
        {
            firmware_image_path = argv[++i];
        }
        else if(strcmp(argv[i], "-m:kb") == 0 && i + 1 < argc)
        {
            parser_return_t pr = parse_value_from_string(argv[++i]);
            if(pr.type == emexParserValueTypeNumber)
            {
                machineOptions.memoryLength = pr.value * 1024;
            }
            else
            {
                diag_error(NULL, "illegal value type used", argv[i]);
                return 1;
            }
        }
        else if((strcmp(argv[i], "-m:mb") == 0 || strcmp(argv[i], "--memory") == 0) && i + 1 < argc)
        {
            parser_return_t pr = parse_value_from_string(argv[++i]);
            if(pr.type == emexParserValueTypeNumber)
            {
                machineOptions.memoryLength = pr.value * 1024 * 1024;
            }
            else
            {
                diag_error(NULL, "illegal value type used", argv[i]);
                return 1;
            }
        }
        else if(strcmp(argv[i], "-m:gb") == 0 && i + 1 < argc)
        {
            parser_return_t pr = parse_value_from_string(argv[++i]);
            if(pr.type == emexParserValueTypeNumber)
            {
                machineOptions.memoryLength = pr.value * 1024 * 1024 * 1024;
            }
            else
            {
                diag_error(NULL, "illegal value type used\n", argv[i]);
                return 1;
            }
        }
        else if(strcmp(argv[i], "--display") == 0 && i + 1 < argc)
        {
            if(strcmp(argv[i + 1], "on") == 0)
            {
                if(!machineSupport.display)
                {
                    diag_warn(NULL, "--display flag is not supported in this distribution of the emex64 toolchain");
                }
                else
                {
                    machineOptions.displayOptions.enabled = true;
                }
            }
            else if(strcmp(argv[i + 1], "off") == 0)
            {
                machineOptions.displayOptions.enabled = false;
            }
            else if(strcmp(argv[i + 1], "required") == 0)
            {
                if(!machineOptions.displayOptions.enabled)
                {
                    diag_error(NULL, "-display flag is not supported in this distribution of the emex64 toolchain");
                    return 1;
                }
                machineOptions.displayOptions.enabled = true;
            }
            else
            {
                diag_error(NULL, "unknown argument supplied to '--display': '%s'", argv[i + 1]);
                return 1;
            }
            i++;
        }
        else if((strcmp(argv[i], "--sata") == 0 || strcmp(argv[i], "--sata:ro") == 0) && i + 1 < argc)
        {
            if(machineOptions.sataDiskCount >= E64_MACHINE_MAX_SATA_DISKS)
            {
                diag_error(NULL, "too many SATA disks, at most %d are supported", E64_MACHINE_MAX_SATA_DISKS);
                return 1;
            }
            machineOptions.sataDisks[machineOptions.sataDiskCount].path = argv[i + 1];
            machineOptions.sataDisks[machineOptions.sataDiskCount].readOnly = strcmp(argv[i], "--sata:ro") == 0;
            machineOptions.sataDiskCount++;
            i++;
        }
        else if((strcmp(argv[i], "--nvme") == 0 || strcmp(argv[i], "--nvme:ro") == 0) && i + 1 < argc)
        {
            if(machineOptions.nvmeDiskCount >= E64_MACHINE_MAX_NVME_DISKS)
            {
                diag_error(NULL, "too many NVMe NAND images, at most %d are supported", E64_MACHINE_MAX_NVME_DISKS);
                return 1;
            }
            machineOptions.nvmeDisks[machineOptions.nvmeDiskCount].path = argv[i + 1];
            machineOptions.nvmeDisks[machineOptions.nvmeDiskCount].readOnly = strcmp(argv[i], "--nvme:ro") == 0;
            machineOptions.nvmeDiskCount++;
            i++;
        }
        else if((strcmp(argv[i], "--usb") == 0 || strcmp(argv[i], "--usb:ro") == 0) && i + 1 < argc)
        {
            if(machineOptions.usbDiskCount >= E64_MACHINE_MAX_USB_DISKS)
            {
                diag_error(NULL, "too many USB drives, at most %d are supported", E64_MACHINE_MAX_USB_DISKS);
                return 1;
            }
            machineOptions.usbDisks[machineOptions.usbDiskCount].path = argv[i + 1];
            machineOptions.usbDisks[machineOptions.usbDiskCount].readOnly = strcmp(argv[i], "--usb:ro") == 0;
            machineOptions.usbDiskCount++;
            i++;
        }
        else if(strcmp(argv[i], "--sound") == 0 && i + 1 < argc)
        {
            if(strcmp(argv[i + 1], "on") == 0)
            {
                machineOptions.soundOptions.enabled = true;
            }
            else if(strcmp(argv[i + 1], "off") == 0)
            {
                machineOptions.soundOptions.enabled = false;
            }
            else
            {
                diag_error(NULL, "unknown argument supplied to '--sound': '%s' (on or off)", argv[i + 1]);
                return 1;
            }
            i++;
        }
        else if(strcmp(argv[i], "--sound:wav") == 0 && i + 1 < argc)
        {
            machineOptions.soundOptions.enabled = true;
            machineOptions.soundOptions.wavPath = argv[i + 1];
            i++;
        }
        else if(strcmp(argv[i], "--net") == 0 && i + 1 < argc)
        {
            if(!machineSupport.network)
            {
                diag_error(NULL, "--net is not supported in this distribution of the emex64 toolchain (no libslirp)");
                return 1;
            }
            if(strcmp(argv[i + 1], "user") != 0)
            {
                diag_error(NULL, "unknown argument supplied to '--net': '%s' (user is the one there is)", argv[i + 1]);
                return 1;
            }
            machineOptions.networkOptions.enabled = true;
            i++;
        }
        else if(strcmp(argv[i], "--net:fwd") == 0 && i + 1 < argc)
        {
            const char *spec = argv[i + 1];
            Boolean udp = false;
            if(strncmp(spec, "udp:", 4) == 0)
            {
                udp = true;
                spec += 4;
            }
            else if(strncmp(spec, "tcp:", 4) == 0)
            {
                spec += 4;
            }
            unsigned int hostPort = 0, guestPort = 0;
            char end = 0;
            if(sscanf(spec, "%u:%u%c", &hostPort, &guestPort, &end) != 2 ||
               hostPort == 0 || hostPort > 65535 || guestPort == 0 || guestPort > 65535)
            {
                diag_error(NULL, "'--net:fwd' takes [udp:]<host port>:<guest port>, not '%s'", argv[i + 1]);
                return 1;
            }
            E64NetworkOptions *n = &machineOptions.networkOptions;
            if(n->forwardCount >= E64_MACHINE_MAX_HOST_FORWARDS)
            {
                diag_error(NULL, "too many forwarded ports, at most %d are supported", E64_MACHINE_MAX_HOST_FORWARDS);
                return 1;
            }
            n->forwards[n->forwardCount].udp = udp;
            n->forwards[n->forwardCount].hostPort = (UInt16)hostPort;
            n->forwards[n->forwardCount].guestPort = (UInt16)guestPort;
            n->forwardCount++;
            i++;
        }
        else if(strcmp(argv[i], "--keyboard") == 0 && i + 1 < argc)
        {
            if(strcmp(argv[i + 1], "off") == 0)
            {
                machineOptions.keyboardPeripheralMode = kE64PeripheralModeOff;
            }
            else if(strcmp(argv[i + 1], "8042") == 0)
            {
                machineOptions.keyboardPeripheralMode = kE64PeripheralMode8042;
            }
            else
            {
                diag_error(NULL, "unknown argument supplied to '--keyboard': '%s'", argv[i + 1]);
                return 1;
            }
            i++;
        }
        else if(strcmp(argv[i], "--mouse") == 0 && i + 1 < argc)
        {
            if(strcmp(argv[i + 1], "off") == 0)
            {
                machineOptions.mousePeripheralMode = kE64PeripheralModeOff;
            }
            else if(strcmp(argv[i + 1], "8042") == 0)
            {
                machineOptions.mousePeripheralMode = kE64PeripheralMode8042;
            }
            else
            {
                diag_error(NULL, "unknown argument supplied to '--mouse': '%s'", argv[i + 1]);
                return 1;
            }
            i++;
        }
        else if(strcmp(argv[i], "--cores") == 0 && i + 1 < argc)
        {
            parser_return_t pr = parse_value_from_string(argv[++i]);
            if(pr.type != emexParserValueTypeNumber || pr.value < 1 || pr.value > 16)
            {
                diag_error(NULL, "'--cores' takes a number from 1 to 16, not '%s'", argv[i]);
                return 1;
            }
            machineOptions.coreCount = (UInt8)pr.value;
        }
        else if(strcmp(argv[i], "--display:resolution") == 0 && i + 2 < argc)
        {
            parser_return_t pr_width = parse_value_from_string(argv[++i]);
            parser_return_t pr_height = parse_value_from_string(argv[++i]);

            if(!machineSupport.display)
            {
                diag_warn(NULL, "--display:resolution flag is not supported in this distribution of the emex64 toolchain");
                continue;
            }

            if(pr_width.type == emexParserValueTypeNumber &&
               pr_height.type == emexParserValueTypeNumber)
            {
                machineOptions.displayOptions.width = pr_width.value;
                machineOptions.displayOptions.height = pr_height.value;
            }
            else
            {
                diag_error(NULL, "illegal arguments supplied to '--display:resolution': '%s' and '%s'", argv[i - 1], argv[i - 2]);
                return 1;
            }
        }
        else if((strcmp(argv[i], "--persistent-store") == 0 ||
                 strcmp(argv[i], "--nvram") == 0) && i + 1 < argc)
        {
            if(persistent_store_path != NULL)
            {
                diag_error(NULL, "specify only one persistent store path");
                return 1;
            }

            legacy_nvram_path = strcmp(argv[i], "--nvram") == 0;
            persistent_store_path = argv[++i];

            if(legacy_nvram_path)
            {
                diag_warn(NULL, "--nvram is deprecated, use --persistent-store instead");
            }
        }
        else
        {
            diag_error(NULL, "unknown option '%s'", argv[i]);
            return 1;
        }
    }

    if(machineOptions.networkOptions.enabled && machineOptions.networkOptions.forwardCount == 0)
    {
        machineOptions.networkOptions.forwards[0].udp = false;
        machineOptions.networkOptions.forwards[0].hostPort = 2222;
        machineOptions.networkOptions.forwards[0].guestPort = 22;
        machineOptions.networkOptions.forwardCount = 1;
    }

    char *default_bootrom_path = NULL;
    if(firmware_image_path == NULL)
    {
        default_bootrom_path = emex64vm_bootrom_resolve();
        if(default_bootrom_path == NULL)
        {
            diag_error(NULL, "failed to obtain default SecureROM");
            return 1;
        }
        firmware_image_path = default_bootrom_path;
    }

    char *implicit_nvram_path = NULL;
    if(persistent_store_path == NULL)
    {
        implicit_nvram_path = emex64vm_legacy_nvram_resolve(firmware_image_path, default_bootrom_path != NULL);
        if(implicit_nvram_path == NULL)
        {
            diag_error(NULL, "failed to resolve default NVRAM path: %s", strerror(errno));
            free(default_bootrom_path);
            return 1;
        }

        persistent_store_path = implicit_nvram_path;
        legacy_nvram_path = true;
    }

    if(legacy_nvram_path && !emex64vm_migrate_nvram(persistent_store_path))
    {
        diag_error(NULL, "failed to migrate legacy NVRAM '%s': %s", persistent_store_path, strerror(errno));
        free(implicit_nvram_path);
        free(default_bootrom_path);
        return 1;
    }

    EFAUTOREL EFStringRef persistentStorePath = EFStringCreateWithCString(kEFAllocatorDefault, persistent_store_path, kEFStringEncodingUTF8);
    free(implicit_nvram_path);
    if(persistentStorePath == NULL)
    {
        diag_error(NULL, "failed to create persistent store path");
        free(default_bootrom_path);
        return 1;
    }

    EFAUTOREL ETPersistentStoreRef persistentStore = ETPersistentStoreCreateAtPath(kEFAllocatorDefault, persistentStorePath);
    if(persistentStore == NULL)
    {
        diag_error(NULL, "failed to create persistent store");
        return 1;
    }

    machineOptions.persistentStore = persistentStore;

    /* creating new emex64 virtual machine instance */
    EFAUTOREL E64MachineRef machine = E64MachineCreateWithOptions(kEFAllocatorDefault, machineOptions);
    if(machine == NULL)
    {
        diag_error(NULL, "failed to allocated machine");
        return 1;
    }

    /* find MMIO Bus for the ecid injection */
    E64MMIOBusRef mmioBus = E64MachineGetMMIOBus(machine);
    if(mmioBus == NULL)
    {
        diag_error(NULL, "failed to aquire mmio bus from machine");
        return 1;
    }

    /* setting syscfg type of shit */
    E64MMIORegionRef sysCfgRegion = E64MMIOBusGetRegionForAddress(mmioBus, EMEX64_SYSCFG_BASE);
    if(sysCfgRegion != NULL)
    {
        E64SysCfgRef sysCfg = E64MMIORegionGetDevice(sysCfgRegion);
        if(sysCfg != NULL && EFGetTypeID(sysCfg) == E64SysCfgGetTypeID())
        {
            E64SysCfgSetExclusiveChipIdentifier(sysCfg, machineOptions.ecid);
        }
    }

    /* loading firmware from file */
    E64MemoryRef memory = E64MachineGetMemory(machine);
    if(memory == NULL)
    {
        diag_error(NULL, "failed to aquire memory from machine");
        return 1;
    }

    if(firmware_image_path != NULL)
    {
        EFAUTOREL EFStringRef firmwareImagePathStr = EFStringCreateWithCString(kEFAllocatorDefault, firmware_image_path, kEFStringEncodingUTF8);
        EFAUTOREL EFFileRef file = EFFileCreateWithPath(kEFAllocatorDefault, EFFilePolicyInData, firmwareImagePathStr);
        if(file == NULL || !E64MemoryLoadMaskROMImage(memory, file))
        {
            diag_error(NULL, "failed to load firmware image");
            return 1;
        }
    }

    /* executing machine finally */
    return E64MachineExecute(machine) == kE64ExceptionNone ? 0 : 1;
}
