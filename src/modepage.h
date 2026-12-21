// SPDX-FileCopyrightText: 2026 Ben Fornefeld <ben.fornefeld@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "components.h"

#include "common/partitioning.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace cutefish::ui {
class BusyIndicator;
class ListView;
}

enum class InstallMode {
    FreeSpace,
    EraseDisk,
    Manual,
};

// How to install on the chosen disk: in unallocated space beside existing
// systems, erasing the whole disk, or partitioning by hand.
class InstallModePage : public Page
{
public:
    explicit InstallModePage(bool uefi);

    void setLoading(const std::string& diskName);
    void setLayout(installer::DiskLayout layout, std::vector<std::string> fileSystems);
    void setError(const std::string& error);
    void takeStateFrom(const InstallModePage& other);

    bool isComplete() const;
    InstallMode selectedMode() const { return m_mode; }
    void selectMode(InstallMode mode);
    void selectRegion(size_t index);

    // Null unless FreeSpace is chosen with a valid unallocated region.
    const installer::PartitionPlan* selectedPlan() const;
    uint64_t selectedFreeSpaceSize() const;
    bool hasLayout() const { return m_hasLayout; }
    const installer::DiskLayout& diskLayout() const { return m_layout; }
    const std::vector<std::string>& fileSystems() const { return m_fileSystems; }

    std::function<void()> onChanged;

    double contentHeight() const override;

protected:
    void layoutContent() override;

private:
    bool showsRegionPicker() const;
    double regionListHeight() const;
    void updateModeRows();
    std::string regionLabel(const installer::PartitionPlan::Region& region) const;

    bool m_uefi;
    bool m_loading = true;
    bool m_hasLayout = false;
    std::string m_diskName;
    std::string m_error;
    std::string m_unavailableReason;
    installer::DiskLayout m_layout;
    std::vector<std::string> m_fileSystems;
    std::vector<installer::FreeSpaceOption> m_options;
    InstallMode m_mode = InstallMode::EraseDisk;
    size_t m_selectedRegion = 0;
    // Preserved across reloads of the same disk when navigating back.
    std::string m_previousDisk;
    std::optional<InstallMode> m_previousMode;
    std::optional<uint64_t> m_previousRegionStart;

    Card* m_modeCard;
    ChoiceRow* m_freeSpaceRow;
    ChoiceRow* m_eraseRow;
    ChoiceRow* m_manualRow;
    cutefish::ui::Label* m_regionLabel;
    Card* m_regionCard;
    cutefish::ui::ListView* m_regionList;
    cutefish::ui::BusyIndicator* m_busy;
    cutefish::ui::Label* m_message;
};
