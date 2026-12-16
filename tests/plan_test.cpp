// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "disks.h"
#include "installjob.h"
#include "plan.h"

#include "base/file.h"

#include <filesystem>
#include <gtest/gtest.h>
#include <unistd.h>

TEST(Plan, newPartition)
{
    EXPECT_EQ(plan::newPartition(2048, 1048576, "U", "EFI"), "start=2048, size=1048576, type=U, name=\"EFI\"\n");
    EXPECT_EQ(plan::newPartition(4096, 100, "L", ""), "start=4096, size=100, type=L\n");
}

TEST(Plan, partitionPaths)
{
    EXPECT_EQ(partitionPath("/dev/sda", 2), "/dev/sda2");
    EXPECT_EQ(partitionPath("/dev/nvme0n1", 1), "/dev/nvme0n1p1");
    EXPECT_EQ(partitionPath("/dev/mmcblk0", 2), "/dev/mmcblk0p2");
    EXPECT_EQ(partitionPath("/dev/loop7", 2), "/dev/loop7p2");
}

TEST(Plan, onDisk)
{
    EXPECT_TRUE(isOnDisk("/dev/sda", "/dev/sda"));
    EXPECT_TRUE(isOnDisk("/dev/sda1", "/dev/sda"));
    EXPECT_TRUE(isOnDisk("/dev/sda12", "/dev/sda"));
    EXPECT_FALSE(isOnDisk("/dev/sdaa", "/dev/sda"));
    EXPECT_FALSE(isOnDisk("/dev/sdb1", "/dev/sda"));
    EXPECT_TRUE(isOnDisk("/dev/nvme0n1p2", "/dev/nvme0n1"));
    EXPECT_FALSE(isOnDisk("/dev/nvme0n10", "/dev/nvme0n1"));
    EXPECT_FALSE(isOnDisk("/dev/loop10", "/dev/loop1"));
    EXPECT_TRUE(isOnDisk("/dev/loop1p1", "/dev/loop1"));
    EXPECT_FALSE(isOnDisk("/dev/loop1p", "/dev/loop1"));
}

TEST(Plan, fstab)
{
    const std::string text = plan::fstab({{"S", "swap", "swap"},
                                          {"H", "/home", "btrfs"},
                                          {"E", "/boot/efi", "vfat"},
                                          {"R", "/", "ext4"},
                                          {"V", "/var", "ext4"}});
    EXPECT_EQ(text, "# <file system> <mount point> <type> <options> <dump> <pass>\n"
                    "UUID=R / ext4 defaults,noatime 0 1\n"
                    "UUID=H /home btrfs defaults,noatime 0 0\n"
                    "UUID=V /var ext4 defaults,noatime 0 2\n"
                    "UUID=E /boot/efi vfat umask=0077,nofail 0 0\n"
                    "UUID=S none swap sw 0 0\n");
}

TEST(Plan, grub)
{
    EXPECT_EQ(plan::grubConfig(), "GRUB_DISABLE_OS_PROBER=false\n"
                                  "GRUB_TIMEOUT_STYLE=hidden\n"
                                  "GRUB_TIMEOUT=0\n"
                                  "GRUB_TERMINAL_OUTPUT=console\n"
                                  "GRUB_GFXPAYLOAD_LINUX=keep\n");
    const std::string script = plan::grubTimeoutScript();
    EXPECT_TRUE(script.starts_with("#!/bin/sh\n"));
    EXPECT_NE(script.find("30_os-prober"), std::string::npos);
    EXPECT_NE(script.find("terminal_output gfxterm\n"), std::string::npos);
    EXPECT_NE(script.find("is_path_readable_by_grub"), std::string::npos);
    EXPECT_NE(script.find("set timeout_style=menu\n"), std::string::npos);
    EXPECT_NE(script.find("set timeout=5\n"), std::string::npos);

    const std::string wrapper = plan::quietGrubLinuxWrapper();
    EXPECT_TRUE(wrapper.starts_with("#!/bin/sh\n"));
    EXPECT_NE(wrapper.find("/etc/grub.d/10_linux.dpkg-divert"), std::string::npos);
    EXPECT_NE(wrapper.find("quiet_boot=\"1\""), std::string::npos);
}

TEST(Plan, mountOrder)
{
    EXPECT_EQ(plan::mountOrder({"/boot/efi", "swap", "/", "/boot", "/home"}),
              (std::vector<size_t> {2, 3, 4, 0, 1}));
}

TEST(Plan, groups)
{
    const std::string groups = "root:x:0:\nsudo:x:27:\naudio:x:29:\nnetdev:x:100:\n";
    EXPECT_EQ(plan::existingGroups(groups, plan::userGroups()), (std::vector<std::string> {"sudo", "audio", "netdev"}));
}

TEST(Plan, accountsServiceUser)
{
    EXPECT_EQ(plan::accountsServiceUser("/var/lib/AccountsService/icons/alice"),
              "[User]\nIcon=/var/lib/AccountsService/icons/alice\nSystemAccount=false\n");
}

TEST(Plan, installedPackages)
{
    const std::string output = "ii  live-boot\nun  live-tools\nii  cutefish-installer:amd64\nrc  calamares\n";
    EXPECT_EQ(plan::installedPackages(output), (std::vector<std::string> {"live-boot", "cutefish-installer"}));
}

TEST(Plan, withoutInitramfsUpdates)
{
    EXPECT_EQ(plan::withoutInitramfsUpdates(""), "update_initramfs=no\n");
    EXPECT_EQ(plan::withoutInitramfsUpdates("update_initramfs=yes\nbackup_initramfs=no\n"),
              "update_initramfs=yes\nbackup_initramfs=no\nupdate_initramfs=no\n");
    EXPECT_EQ(plan::withoutInitramfsUpdates("update_initramfs=all"), "update_initramfs=all\nupdate_initramfs=no\n");
}

TEST(Plan, unsquashfsProgress)
{
    EXPECT_DOUBLE_EQ(*plan::unsquashfsProgress("42"), 0.42);
    EXPECT_DOUBLE_EQ(*plan::unsquashfsProgress("100"), 1);
    EXPECT_FALSE(plan::unsquashfsProgress("Parallel unsquashfs: Using 16 processors"));
    EXPECT_FALSE(plan::unsquashfsProgress("140"));
}

TEST(Plan, codename)
{
    EXPECT_EQ(plan::codename("PRETTY_NAME=\"Debian GNU/Linux 13 (trixie)\"\nVERSION_CODENAME=trixie\n"), "trixie");
    EXPECT_EQ(plan::codename("ID=debian\n"), "");
}

TEST(Plan, defaultLocale)
{
    EXPECT_EQ(plan::defaultLocale("", "de_DE.UTF-8"), "LANG=de_DE.UTF-8\n");
    EXPECT_EQ(plan::defaultLocale("LANG=en_US.UTF-8\n", "ja_JP.UTF-8"), "LANG=ja_JP.UTF-8\n");
    EXPECT_EQ(plan::defaultLocale("#  File generated by update-locale\nLANG=en_US.UTF-8\nLANGUAGE=en_US:en\n"
                                  "LC_TIME=en_SG.UTF-8\nLC_MESSAGES=en_US.UTF-8\nLC_ALL=C\n",
                                  "zh_TW.UTF-8"),
              "LANG=zh_TW.UTF-8\n#  File generated by update-locale\nLC_TIME=en_SG.UTF-8\n");
}

TEST(Plan, localeGen)
{
    EXPECT_EQ(plan::localeGen("", "de_DE.UTF-8"), "de_DE.UTF-8 UTF-8\n");
    EXPECT_EQ(plan::localeGen("en_US.UTF-8 UTF-8\n", "de_DE.UTF-8"), "en_US.UTF-8 UTF-8\nde_DE.UTF-8 UTF-8\n");
    EXPECT_EQ(plan::localeGen("# This file lists locales\n\n# de_DE ISO-8859-1\n#  de_DE.UTF-8   UTF-8\n"
                              "en_US.UTF-8 UTF-8\n",
                              "de_DE.UTF-8"),
              "# This file lists locales\n\n# de_DE ISO-8859-1\nde_DE.UTF-8 UTF-8\nen_US.UTF-8 UTF-8\n");
    EXPECT_EQ(plan::localeGen("en_US.UTF-8 UTF-8\n", "en_US.UTF-8"), "en_US.UTF-8 UTF-8\n");
}

TEST(Plan, writeLanguage)
{
    namespace file = cutefish::base::file;
    const std::filesystem::path root = std::filesystem::temp_directory_path()
            / ("installer-root-" + std::to_string(::getpid()));
    std::filesystem::create_directories(root / "etc/default");
    ASSERT_TRUE(file::writeAtomically((root / "etc/default/locale").string(), "LANG=en_US.UTF-8\n"));
    ASSERT_TRUE(file::writeAtomically((root / "etc/locale.gen").string(), "en_US.UTF-8 UTF-8\n"));

    ASSERT_TRUE(InstallJob::writeLanguage(root.string(), "ko_KR.UTF-8"));
    EXPECT_EQ(file::read((root / "etc/default/locale").string()), "LANG=ko_KR.UTF-8\n");
    EXPECT_EQ(file::read((root / "etc/locale.gen").string()), "en_US.UTF-8 UTF-8\nko_KR.UTF-8 UTF-8\n");

    // A second choice replaces the system language; both locales are made.
    ASSERT_TRUE(InstallJob::writeLanguage(root.string(), "fr_FR.UTF-8"));
    EXPECT_EQ(file::read((root / "etc/default/locale").string()), "LANG=fr_FR.UTF-8\n");
    EXPECT_EQ(file::read((root / "etc/locale.gen").string()),
              "en_US.UTF-8 UTF-8\nko_KR.UTF-8 UTF-8\nfr_FR.UTF-8 UTF-8\n");
    std::filesystem::remove_all(root);
}

TEST(Plan, keyboardConfigAndWrite)
{
    namespace file = cutefish::base::file;
    EXPECT_EQ(plan::keyboardConfig("", "hu"),
              "XKBMODEL=\"pc105\"\nXKBLAYOUT=\"hu\"\nXKBVARIANT=\"\"\n");
    EXPECT_EQ(plan::keyboardConfig("XKBMODEL=\"pc105\"\nXKBLAYOUT=\"us\"\nXKBVARIANT=\"intl\"\nXKBOPTIONS=\"\"\n",
                                   "hu"),
              "XKBMODEL=\"pc105\"\nXKBLAYOUT=\"hu\"\nXKBVARIANT=\"\"\nXKBOPTIONS=\"\"\n");

    const std::filesystem::path root = std::filesystem::temp_directory_path()
            / ("installer-keyboard-" + std::to_string(::getpid()));
    std::filesystem::create_directories(root / "etc/default");
    ASSERT_TRUE(file::writeAtomically((root / "etc/default/keyboard").string(),
                                      "XKBMODEL=\"pc105\"\nXKBLAYOUT=\"us\"\n"));
    ASSERT_TRUE(InstallJob::writeKeyboard(root.string(), "hu"));
    EXPECT_EQ(file::read((root / "etc/default/keyboard").string()),
              "XKBMODEL=\"pc105\"\nXKBLAYOUT=\"hu\"\nXKBVARIANT=\"\"\n");
    std::filesystem::remove_all(root);
}
