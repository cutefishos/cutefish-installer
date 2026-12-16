// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "plan.h"

#include "common/partitioning.h"

#include "base/strings.h"

#include <algorithm>
#include <set>

namespace strings = cutefish::base::strings;

namespace plan {

std::string fstab(const std::vector<Mount>& mounts)
{
    std::string text = "# <file system> <mount point> <type> <options> <dump> <pass>\n";
    std::vector<std::string> mountPoints;
    for (const Mount& mount : mounts)
        mountPoints.push_back(mount.mountPoint);
    for (const size_t index : mountOrder(mountPoints)) {
        const Mount& mount = mounts[index];
        const std::string device = "UUID=" + mount.uuid;
        if (mount.mountPoint == installer::kMountSwap) {
            text += device + " none swap sw 0 0\n";
        } else if (mount.fsType == "vfat") {
            // nofail keeps /boot/efi off local-fs.target without automount,
            // which grub-install skips when reading mountinfo.
            const char* options = mount.mountPoint == "/boot/efi"
                    ? "umask=0077,nofail 0 0"
                    : "umask=0077 0 1";
            text += device + ' ' + mount.mountPoint + " vfat " + options + '\n';
        } else {
            // fsck checks ext4 only: the root first, the rest after it.
            const char* pass = mount.fsType != "ext4" ? "0" : mount.mountPoint == "/" ? "1" : "2";
            text += device + ' ' + mount.mountPoint + ' ' + mount.fsType + " defaults,noatime 0 " + pass + '\n';
        }
    }
    return text;
}

std::string newPartition(uint64_t startSector, uint64_t sizeSectors, const std::string& type, const std::string& name)
{
    std::string line = "start=" + std::to_string(startSector) + ", size=" + std::to_string(sizeSectors) + ", type=" + type;
    if (!name.empty())
        line += ", name=\"" + name + '"';
    return line + '\n';
}

std::vector<size_t> mountOrder(const std::vector<std::string>& mountPoints)
{
    const auto depth = [&mountPoints](size_t index) {
        const std::string& mountPoint = mountPoints[index];
        if (mountPoint == installer::kMountSwap)
            return size_t(1000);
        return mountPoint == "/" ? size_t(0) : size_t(std::count(mountPoint.begin(), mountPoint.end(), '/'));
    };
    std::vector<size_t> order(mountPoints.size());
    for (size_t i = 0; i < order.size(); ++i)
        order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&depth](size_t a, size_t b) { return depth(a) < depth(b); });
    return order;
}

std::string hosts(const std::string& hostName)
{
    return "127.0.0.1\tlocalhost\n"
           "127.0.1.1\t" + hostName + "\n"
           "\n"
           "::1\t\tlocalhost ip6-localhost ip6-loopback\n"
           "ff02::1\t\tip6-allnodes\n"
           "ff02::2\t\tip6-allrouters\n";
}

std::string defaultLocale(std::string_view defaultLocaleFile, const std::string& locale)
{
    std::string text = "LANG=" + locale + '\n';
    for (const std::string& line : strings::split(defaultLocaleFile, '\n')) {
        // Each of these would put the messages in another language.
        if (line.empty() || line.starts_with("LANG=") || line.starts_with("LANGUAGE=") || line.starts_with("LC_ALL=")
            || line.starts_with("LC_MESSAGES="))
            continue;
        text += line + '\n';
    }
    return text;
}

std::string localeGen(std::string_view localeGenFile, const std::string& locale)
{
    const std::vector<std::string> entry {locale, "UTF-8"};
    std::string_view body = localeGenFile;
    if (body.ends_with('\n'))
        body.remove_suffix(1);
    std::string text;
    bool enabled = false;
    for (const std::string& line : body.empty() ? std::vector<std::string>() : strings::split(body, '\n')) {
        std::string_view uncommented = line;
        while (uncommented.starts_with('#'))
            uncommented.remove_prefix(1);
        if (!enabled && strings::splitWhitespace(uncommented) == entry) {
            text += locale + " UTF-8\n";
            enabled = true;
            continue;
        }
        text += line + '\n';
    }
    if (!enabled)
        text += locale + " UTF-8\n";
    return text;
}

std::string keyboardConfig(std::string_view keyboardFile, const std::string& layout)
{
    std::string_view body = keyboardFile;
    if (body.ends_with('\n'))
        body.remove_suffix(1);
    std::string text;
    bool hasLayout = false;
    bool hasVariant = false;
    for (const std::string& line : body.empty() ? std::vector<std::string>() : strings::split(body, '\n')) {
        const std::string_view trimmed = strings::trimmed(line);
        if (trimmed.starts_with("XKBLAYOUT=")) {
            if (!hasLayout) {
                text += "XKBLAYOUT=\"" + layout + "\"\n";
                hasLayout = true;
            }
            continue;
        }
        if (trimmed.starts_with("XKBVARIANT=")) {
            if (!hasVariant) {
                text += "XKBVARIANT=\"\"\n";
                hasVariant = true;
            }
            continue;
        }
        text += line + '\n';
    }
    if (text.empty())
        text = "XKBMODEL=\"pc105\"\n";
    if (!hasLayout)
        text += "XKBLAYOUT=\"" + layout + "\"\n";
    if (!hasVariant)
        text += "XKBVARIANT=\"\"\n";
    return text;
}

std::string accountsServiceUser(const std::string& icon)
{
    return "[User]\n"
           "Icon=" + icon + "\n"
           "SystemAccount=false\n";
}

std::vector<std::string> existingGroups(std::string_view groupFile, const std::vector<std::string>& wanted)
{
    std::set<std::string> listed;
    for (const std::string& line : strings::split(groupFile, '\n')) {
        const size_t colon = line.find(':');
        if (colon != std::string::npos)
            listed.insert(line.substr(0, colon));
    }
    std::vector<std::string> groups;
    for (const std::string& group : wanted) {
        if (listed.contains(group))
            groups.push_back(group);
    }
    return groups;
}

const std::vector<std::string>& userGroups()
{
    static const std::vector<std::string> groups {"sudo", "adm", "audio", "video", "plugdev", "netdev",
                                                  "bluetooth", "lpadmin", "scanner", "cdrom", "dip"};
    return groups;
}

const std::vector<std::string>& livePackages()
{
    static const std::vector<std::string> packages {
            "live-boot",   "live-boot-doc", "live-boot-initramfs-tools", "live-config", "live-config-doc",
            "live-config-systemd", "live-tools", "live-task-localisation", "live-task-recommended",
            "cutefish-installer", "calamares", "calamares-settings-debian"};
    return packages;
}

std::string withoutInitramfsUpdates(std::string_view updateInitramfsConf)
{
    // update-initramfs sources the file, so the last assignment wins.
    std::string text(updateInitramfsConf);
    if (!text.empty() && !text.ends_with('\n'))
        text += '\n';
    return text + "update_initramfs=no\n";
}

std::vector<std::string> installedPackages(std::string_view dpkgQueryOutput)
{
    std::vector<std::string> packages;
    for (const std::string& line : strings::split(dpkgQueryOutput, '\n')) {
        const std::vector<std::string> fields = strings::splitWhitespace(line);
        if (fields.size() == 2 && fields[0] == "ii")
            packages.push_back(fields[1].substr(0, fields[1].find(':')));
    }
    return packages;
}

std::vector<std::string> bootloaderPackages(bool uefi)
{
#if defined(__aarch64__)
    (void)uefi;
    return {"grub-efi-arm64"};
#else
    if (uefi)
        return {"grub-efi-amd64"};
    return {"grub-pc"};
#endif
}

std::string efiTarget()
{
#if defined(__aarch64__)
    return "arm64-efi";
#else
    return "x86_64-efi";
#endif
}

std::string grubConfig()
{
    return "GRUB_DISABLE_OS_PROBER=false\n"
           "GRUB_TIMEOUT_STYLE=hidden\n"
           "GRUB_TIMEOUT=0\n"
           "GRUB_TERMINAL_OUTPUT=console\n"
           "GRUB_GFXPAYLOAD_LINUX=keep\n";
}

std::string grubTimeoutScript()
{
    return "#!/bin/sh\n"
           "set -e\n"
           "\n"
           "if [ -r /boot/grub/grub.cfg.new ] && awk '\n"
           "/^### BEGIN \\/etc\\/grub\\.d\\/30_os-prober ###$/ { inside = 1; next }\n"
           "/^### END \\/etc\\/grub\\.d\\/30_os-prober ###$/ { inside = 0 }\n"
           "inside && /menuentry / { found = 1; exit }\n"
           "END { exit (found ? 0 : 1) }\n"
           "' /boot/grub/grub.cfg.new; then\n"
           "    . /usr/share/grub/grub-mkconfig_lib\n"
           "    cat << 'EOF'\n"
           "if loadfont unicode ; then\n"
           "  set gfxmode=auto\n"
           "  load_video\n"
           "  insmod gfxterm\n"
           "  terminal_output gfxterm\n"
           "EOF\n"
           "    theme=/usr/share/grub/themes/cutefish/theme.txt\n"
           "    if [ -f \"${theme}\" ] && is_path_readable_by_grub \"${theme}\"; then\n"
           "        prepare_grub_to_access_device \"$(grub-probe --target=device \"${theme}\")\"\n"
           "        theme_path=\"$(make_system_path_relative_to_its_root \"${theme}\")\"\n"
           "        cat << EOF\n"
           "  insmod gfxmenu\n"
           "  insmod png\n"
           "  set theme=(\\$root)${theme_path}\n"
           "  export theme\n"
           "EOF\n"
           "    fi\n"
           "    cat << 'EOF'\n"
           "fi\n"
           "set timeout_style=menu\n"
           "if [ \"${timeout}\" = 0 ]; then\n"
           "  set timeout=5\n"
           "fi\n"
           "EOF\n"
           "fi\n";
}

std::string quietGrubLinuxWrapper()
{
    return "#!/bin/sh\n"
           "set -e\n"
           "\n"
           "[ -r /etc/grub.d/10_linux.dpkg-divert ]\n"
           "sed 's/^quiet_boot=\"0\"$/quiet_boot=\"1\"/' /etc/grub.d/10_linux.dpkg-divert | /bin/sh\n";
}

std::optional<double> unsquashfsProgress(std::string_view line)
{
    const std::optional<int> percent = strings::toNumber<int>(strings::trimmed(line));
    if (!percent || *percent < 0 || *percent > 100)
        return std::nullopt;
    return *percent / 100.0;
}

std::string codename(std::string_view osRelease)
{
    for (const std::string& line : strings::split(osRelease, '\n')) {
        if (!line.starts_with("VERSION_CODENAME="))
            continue;
        std::string value = line.substr(17);
        value.erase(std::remove(value.begin(), value.end(), '"'), value.end());
        return value;
    }
    return {};
}

} // namespace plan
