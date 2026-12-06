// SPDX-FileCopyrightText: 2026 Ben Fornefeld <ben.fornefeld@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "modepage.h"

#include "base/i18n.h"
#include "ui/cell_layout.h"
#include "ui/list_view.h"
#include "ui/progress_bar.h"
#include "ui/theme.h"

#include <algorithm>

using namespace cutefish::ui;
using cutefish::i18n::format;
using cutefish::i18n::tr;

static constexpr double kSectionGap = 12;
static constexpr double kLabelGap = 6;
// Half a row at the list's end says that it scrolls while keeping the header icon visible.
static constexpr double kMaxRegionRowsShown = 1.5;

static ChoiceRow* addModeRow(Card* card, const char* icon, std::string title, bool separator)
{
    ChoiceRow* row = card->addChild<ChoiceRow>();
    row->setCard(card);
    row->setIconName(icon);
    row->setTitle(std::move(title));
    row->setSeparatorVisible(separator);
    return row;
}

InstallModePage::InstallModePage(bool uefi)
    : m_uefi(uefi)
{
    setThemeIcon("drive-harddisk");
    setTitle(tr("How to Install"));
    setSubtitle({});

    m_modeCard = content()->addChild<Card>();
    m_modeCard->setClipsChildren(true);
    m_modeCard->setChildClipRadius(kCardRadius);
    m_freeSpaceRow = addModeRow(m_modeCard, "drive-harddisk", tr("Install in Free Space"), true);
    m_eraseRow = addModeRow(m_modeCard, "edit-clear", tr("Erase Disk and Install"), true);
    m_manualRow = addModeRow(m_modeCard, "preferences-system", tr("Partition Manually"), false);
    m_freeSpaceRow->onClicked = [this] { selectMode(InstallMode::FreeSpace); };
    m_eraseRow->onClicked = [this] { selectMode(InstallMode::EraseDisk); };
    m_manualRow->onClicked = [this] { selectMode(InstallMode::Manual); };

    m_regionLabel = addLabel(content(), tr("Unallocated Space"), 12, 600);
    m_regionCard = content()->addChild<Card>();
    m_regionList = addChoiceList(m_regionCard, ChoiceRow::kHeight);
    m_regionList->bindItem = [this](View* item, size_t row) {
        auto* choice = static_cast<ChoiceRow*>(item);
        const installer::FreeSpaceOption& option = m_options[row];
        choice->setTitle(regionLabel(option.region));
        choice->setSelected(row == m_selectedRegion);
        choice->setSeparatorVisible(row + 1 < m_options.size());
        choice->onClicked = [this, row] { selectRegion(row); };
    };

    m_busy = content()->addChild<BusyIndicator>();
    m_message = addLabel(content(), {}, 14);
    m_message->setTextAlignment(Label::TextAlignment::Center);
    m_message->setWrap(true);

    setLoading({});
}

void InstallModePage::setLoading(const std::string& diskName)
{
    if (m_hasLayout) {
        m_previousDisk = m_layout.disk;
        m_previousMode = m_mode;
        m_previousRegionStart = m_selectedRegion < m_options.size()
                ? std::optional<uint64_t>(m_options[m_selectedRegion].region.start)
                : std::nullopt;
    }
    m_loading = true;
    m_hasLayout = false;
    m_diskName = diskName;
    m_error.clear();
    m_unavailableReason.clear();
    m_options.clear();
    m_selectedRegion = 0;
    m_mode = InstallMode::EraseDisk;
    setSubtitle(diskName);
    m_regionList->setRowCount(0);
    m_message->setText({});
    requestLayout();
}

void InstallModePage::setLayout(installer::DiskLayout layout, std::vector<std::string> fileSystems)
{
    m_loading = false;
    m_hasLayout = true;
    m_error.clear();
    m_layout = std::move(layout);
    m_fileSystems = std::move(fileSystems);
    m_options = installer::PartitionPlan::freeSpaceOptions(m_layout, m_uefi);
    m_unavailableReason = m_options.empty() ? installer::PartitionPlan::freeSpaceProblem(m_layout, m_uefi)
                                            : std::string();

    m_selectedRegion = 0;
    for (size_t i = 1; i < m_options.size(); ++i) {
        if (m_options[i].region.size > m_options[m_selectedRegion].region.size)
            m_selectedRegion = i;
    }

    m_mode = m_options.empty() ? InstallMode::EraseDisk : InstallMode::FreeSpace;
    if (m_layout.disk == m_previousDisk) {
        if (m_previousRegionStart) {
            for (size_t i = 0; i < m_options.size(); ++i) {
                if (m_options[i].region.start == *m_previousRegionStart) {
                    m_selectedRegion = i;
                    break;
                }
            }
        }
        if (m_previousMode && (*m_previousMode != InstallMode::FreeSpace || !m_options.empty()))
            m_mode = *m_previousMode;
    }
    m_previousDisk.clear();
    m_previousMode.reset();
    m_previousRegionStart.reset();

    m_regionList->setRowCount(m_options.size());
    m_regionList->reload();
    m_message->setText({});
    updateModeRows();
    requestLayout();
    if (onChanged)
        onChanged();
}

void InstallModePage::setError(const std::string& error)
{
    m_loading = false;
    m_hasLayout = false;
    m_error = error;
    m_options.clear();
    m_regionList->setRowCount(0);
    m_message->setText(format(tr("The disk cannot be read: {error}"), {{"error", error}}));
    requestLayout();
    if (onChanged)
        onChanged();
}

void InstallModePage::takeStateFrom(const InstallModePage& other)
{
    m_diskName = other.m_diskName;
    setSubtitle(m_diskName);
    if (other.m_loading) {
        setLoading(m_diskName);
        return;
    }
    if (!other.m_error.empty()) {
        setError(other.m_error);
        return;
    }
    if (!other.m_hasLayout)
        return;

    m_previousDisk = other.m_layout.disk;
    m_previousMode = other.m_mode;
    m_previousRegionStart = other.m_selectedRegion < other.m_options.size()
            ? std::optional<uint64_t>(other.m_options[other.m_selectedRegion].region.start)
            : std::nullopt;
    setLayout(other.m_layout, other.m_fileSystems);
}

bool InstallModePage::isComplete() const
{
    if (m_loading || !m_error.empty() || !m_hasLayout)
        return false;
    if (m_mode == InstallMode::FreeSpace)
        return selectedPlan() != nullptr;
    return true;
}

void InstallModePage::selectMode(InstallMode mode)
{
    if (mode == InstallMode::FreeSpace && m_options.empty())
        return;
    if (m_mode == mode)
        return;
    m_mode = mode;
    updateModeRows();
    requestLayout();
    if (onChanged)
        onChanged();
}

void InstallModePage::selectRegion(size_t index)
{
    if (index >= m_options.size() || index == m_selectedRegion)
        return;
    m_selectedRegion = index;
    m_regionList->reload();
    updateModeRows();
    if (onChanged)
        onChanged();
}

const installer::PartitionPlan* InstallModePage::selectedPlan() const
{
    if (m_mode != InstallMode::FreeSpace || m_selectedRegion >= m_options.size())
        return nullptr;
    return &m_options[m_selectedRegion].plan;
}

uint64_t InstallModePage::selectedFreeSpaceSize() const
{
    if (m_selectedRegion >= m_options.size())
        return 0;
    return m_options[m_selectedRegion].region.size;
}

bool InstallModePage::showsRegionPicker() const
{
    return !m_loading && m_error.empty() && m_hasLayout && m_mode == InstallMode::FreeSpace && m_options.size() > 1;
}

double InstallModePage::regionListHeight() const
{
    return std::min(double(m_options.size()), kMaxRegionRowsShown) * ChoiceRow::kHeight;
}

void InstallModePage::updateModeRows()
{
    const bool freeSpaceAvailable = !m_options.empty();
    m_freeSpaceRow->setEnabled(freeSpaceAvailable);
    if (!freeSpaceAvailable) {
        m_freeSpaceRow->setDetail(m_unavailableReason);
    } else {
        // TRANSLATORS: Under "Install in Free Space"; {size} is a size such as "50.0 GB".
        m_freeSpaceRow->setDetail(format(tr("Uses {size}; existing partitions stay untouched."),
                                         {{"size", formatSize(m_options[m_selectedRegion].region.size)}}));
    }

    const std::string target = m_diskName.empty() ? m_layout.disk : m_diskName;
    m_eraseRow->setDetail(format(tr("Erases everything on {disk}."), {{"disk", target}}));
    m_manualRow->setDetail(tr("Create, delete or choose partitions yourself."));

    m_freeSpaceRow->setSelected(m_mode == InstallMode::FreeSpace);
    m_eraseRow->setSelected(m_mode == InstallMode::EraseDisk);
    m_manualRow->setSelected(m_mode == InstallMode::Manual);
}

std::string InstallModePage::regionLabel(const installer::PartitionPlan::Region& region) const
{
    const installer::ExistingPartition* previous = nullptr;
    for (const installer::ExistingPartition& partition : m_layout.partitions) {
        if (partition.start + partition.size <= region.start) {
            if (!previous || partition.start > previous->start)
                previous = &partition;
        }
    }
    const std::string size = formatSize(region.size);
    if (!previous) {
        // TRANSLATORS: One unallocated region; {size} is its size such as "50.0 GB".
        return format(tr("{size} · At the start of the disk"), {{"size", size}});
    }
    const std::string name = !previous->label.empty() ? previous->label : previous->path;
    // TRANSLATORS: One unallocated region; {size} is its size such as "50.0 GB", {partition} is the preceding partition's label or path.
    return format(tr("{size} · After {partition}"), {{"size", size}, {"partition", name}});
}

double InstallModePage::contentHeight() const
{
    if (m_loading || !m_error.empty())
        return 64;
    double height = 3 * ChoiceRow::kTallHeight;
    if (showsRegionPicker())
        height += kSectionGap + m_regionLabel->sizeHint().height + kLabelGap + regionListHeight();
    return height;
}

void InstallModePage::layoutContent()
{
    const RectF bounds = content()->localRect();
    m_busy->setVisible(m_loading);
    m_busy->setRunning(m_loading);
    m_busy->setGeometry({rounding::centeredStart(bounds.width, 22), rounding::centeredStart(bounds.height, 22), 22, 22});

    const bool ready = !m_loading && m_error.empty() && m_hasLayout;
    m_modeCard->setVisible(ready);
    const double modeCardHeight = 3 * ChoiceRow::kTallHeight;
    m_modeCard->setGeometry({0, 0, bounds.width, modeCardHeight});
    m_freeSpaceRow->setGeometry({0, 0, bounds.width, ChoiceRow::kTallHeight});
    m_eraseRow->setGeometry({0, ChoiceRow::kTallHeight, bounds.width, ChoiceRow::kTallHeight});
    m_manualRow->setGeometry({0, 2 * ChoiceRow::kTallHeight, bounds.width, ChoiceRow::kTallHeight});

    const bool showRegions = showsRegionPicker();
    m_regionLabel->setVisible(showRegions);
    m_regionCard->setVisible(showRegions);
    if (showRegions) {
        m_regionLabel->setColor(Theme::current().disabledText);
        const double labelHeight = m_regionLabel->sizeHint().height;
        const double labelY = modeCardHeight + kSectionGap;
        m_regionLabel->setGeometry({kCardPadding, labelY, bounds.width - 2 * kCardPadding, labelHeight});
        const double cardY = labelY + labelHeight + kLabelGap;
        m_regionCard->setGeometry({0, cardY, bounds.width, regionListHeight()});
        m_regionList->setGeometry(m_regionCard->localRect());
    }

    m_message->setVisible(!m_loading && !m_message->text().empty());
    m_message->setColor(Theme::current().disabledText);
    const double messageHeight = m_message->heightForWidth(bounds.width);
    m_message->setGeometry({0, rounding::centeredStart(bounds.height, messageHeight), bounds.width, messageHeight});
}
