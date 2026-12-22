// SPDX-License-Identifier: GPL-3.0-only
#include "diagnostics_panel.hpp"

#include <algorithm>

#include "app/doctor_texts.hpp"
#include "base/translation.hpp"
#include "ui/containers.hpp"
#include "ui/controls.hpp"
#include "ui/tree_box.hpp"
#include "world/hex_model.hpp"

namespace eggbert {

namespace {

Phrase tr(std::string_view text, int count = -1) {
    return translate("eggbert::DiagnosticsPanel", text, count);
}

constexpr int indexRole = 0;

std::string fromView(std::string_view text) {
    return std::string(text);
}

std::string severityText(Severity severity) {
    switch (severity) {
    case Severity::error:
        return tr("Error");
    case Severity::warning:
        return tr("Warning");
    case Severity::note:
        return tr("Note");
    }
    return {};
}

std::string hexOf(std::span<const std::byte> bytes) {
    constexpr std::size_t shown = 16;
    auto text = formatHex(bytes.first(std::min(bytes.size(), shown)));
    if (bytes.size() > shown) {
        text += " ...";
    }
    return text;
}

} // namespace

std::string formatByteDifferences(const WorldDocument &document, bool againstOriginal) {
    const auto reference = againstOriginal ? document.originalBytes() : document.savedBytes();
    const auto ranges =
        againstOriginal ? document.changedRangesFromOriginal() : document.unsavedRanges();
    StringList lines;
    std::size_t total = 0;
    for (const auto &range : ranges) {
        total += range.size;
    }
    lines << (againstOriginal
                  ? tr("%1 byte(s) in %2 range(s) differ from the file as opened.")
                  : tr("%1 byte(s) in %2 range(s) differ from the saved file."))
                 .arg(total)
                 .arg(ranges.size());
    constexpr std::size_t listed = 500;
    for (std::size_t index = 0; index < ranges.size() && index < listed; ++index) {
        const auto &range = ranges[index];
        lines << tr("Offset %1, %2 byte(s), %3: %4 -> %5")
                     .arg(range.offset)
                     .arg(range.size)
                     .arg(offsetLabel(document.probe(), range.offset))
                     .arg(hexOf(reference.subspan(range.offset, range.size)))
                     .arg(hexOf(document.currentBytes().subspan(range.offset, range.size)));
    }
    if (ranges.size() > listed) {
        lines << tr("... and %1 more range(s)").arg(ranges.size() - listed);
    }
    return lines.join("\n");
}

std::string formatFix(const WorldDocument &document, const DoctorFix &fix) {
    StringList lines;
    lines << fromView(fix.label);
    for (const auto &change : fix.changes) {
        lines << tr("Offset %1, %2 byte(s), %3: %4 -> %5")
                     .arg(change.offset)
                     .arg(change.after.size())
                     .arg(offsetLabel(document.probe(), change.offset))
                     .arg(hexOf(change.before))
                     .arg(hexOf(change.after));
    }
    return lines.join("\n");
}

DiagnosticsPanel::DiagnosticsPanel() {
    setContentsMargins(4, 4, 4, 4);
    setMinHeight(180);

    summary_ = make<ui::Label>();
    summary_->setObjectName("diagnosticsSummary");
    summary_->setWordWrap(true);

    auto *filters = make<ui::Row>();
    const auto addFilter = [&](const std::string &name, const std::string &text) {
        auto *box = filters->make<ui::CheckBox>(text);
        box->setObjectName(name);
        box->setChecked(true);
        box->toggled.connect([this] { rebuildList(); });
        return box;
    };
    showErrors_ = addFilter("showErrorsCheck", tr("Errors"));
    showWarnings_ = addFilter("showWarningsCheck", tr("Warnings"));
    showNotes_ = addFilter("showNotesCheck", tr("Notes"));
    filters->addStretch();
    auto *validateButton = filters->make<ui::Button>(tr("Validate"));
    validateButton->setObjectName("validateButton");
    validateButton->clicked.connect([this] { validate(); });

    tree_ = makeStretched<ui::TreeBox>();
    tree_->setObjectName("diagnosticsTree");
    tree_->setAccessibleName(tr("World Doctor findings"));
    tree_->setFlat(true);
    tree_->setHeaderLabels({tr("Severity"), tr("Rule"), tr("Finding"), tr("Offset")});
    // The finding takes the width that is left and wraps onto as many lines
    // as it needs, so that it can be read without a tooltip or scrolling.
    tree_->setColumnModes(ui::TreeBox::Width::contents);
    tree_->setColumnMode(2, ui::TreeBox::Width::wrapped);

    detail_ = make<ui::Label>();
    detail_->setObjectName("diagnosticsDetail");
    detail_->setWordWrap(true);
    detail_->setCopyable(true);

    fixButton_ = make<ui::Button>(tr("Review Proposed Fix..."));
    fixButton_->setObjectName("fixButton");
    fixButton_->setEnabled(false);

    tree_->currentItemChanged.connect([this] {
        const auto *finding = selectedFinding();
        if (finding == nullptr) {
            detail_->clear();
            fixButton_->setEnabled(false);
            return;
        }
        detail_->setText(
            tr("%1\nBasis: %2. %3\nBytes: offset %4, length %5%6")
                .arg(findingText(*finding), confidenceText(finding->confidence),
                     fromView(finding->evidence))
                .arg(finding->range.offset)
                .arg(finding->range.size)
                .arg(finding->profile == GameProfile::unknown
                         ? std::string()
                         : tr("\nJudged for: %1").arg(profileDisplayName(finding->profile))));
        fixButton_->setEnabled(finding->fix.has_value() && tab_ &&
                               tab_->document().isWritable());
    });
    tree_->itemActivated.connect([this](ui::TreeItem *item) {
        if (item != nullptr) {
            findingActivated(item->data(indexRole).toInt());
        }
    });
    fixButton_->clicked.connect([this] {
        if (const auto *item = tree_->currentItem()) {
            fixRequested(item->data(indexRole).toInt());
        }
    });
    setMinimumHeight(180);
    validate();
}

void DiagnosticsPanel::setTab(DocumentTab *tab) {
    if (tab_ == tab) {
        return;
    }
    if (tab_) {
        following_.clear();
    }
    tab_ = tab;
    if (tab_) {
        // The audit is a single fast pass, so it simply reruns after edits.
        following_.push_back(tab_->documentChanged.listen([this] { validate(); }));
        following_.push_back(tab_->profileChanged.listen([this] { validate(); }));
    }
    validate();
}

void DiagnosticsPanel::validate() {
    report_ = tab_ ? runDoctor(tab_->document().view(), tab_->profile()) : DoctorReport{};
    rebuildList();
}

std::string DiagnosticsPanel::summaryText() const {
    return summary_->text();
}

void DiagnosticsPanel::setShown(Severity severity, bool shown) {
    (severity == Severity::error ? showErrors_
     : severity == Severity::warning ? showWarnings_
                                     : showNotes_)
        ->setChecked(shown);
}

void DiagnosticsPanel::rebuildList() {
    tree_->clear();
    detail_->clear();
    fixButton_->setEnabled(false);
    if (!tab_) {
        summary_->setText(tr("No document."));
        return;
    }
    auto summary = tr("%1 error(s), %2 warning(s), %3 note(s).")
                       .arg(report_.count(Severity::error))
                       .arg(report_.count(Severity::warning))
                       .arg(report_.count(Severity::note));
    summary += ' ' +
               (tab_->profile() == GameProfile::unknown
                    ? tr("No game profile is chosen, so game-specific rules were skipped.")
                    : tr("Judged for %1.").arg(profileDisplayName(tab_->profile())));
    summary += ' ' +
               tr("World Doctor checks structure and verified limits; it does not judge whether "
                  "a world can be completed.");
    summary_->setText(summary);
    for (std::size_t index = 0; index < report_.findings.size(); ++index) {
        const auto &finding = report_.findings[index];
        const bool shown = finding.severity == Severity::error     ? showErrors_->isChecked()
                           : finding.severity == Severity::warning ? showWarnings_->isChecked()
                                                                   : showNotes_->isChecked();
        if (!shown) {
            continue;
        }
        auto *item = tree_->addItem();
        item->setData(indexRole, static_cast<int>(index));
        item->setText(0, severityText(finding.severity));
        item->setText(1, fromView(finding.ruleId));
        item->setText(2, findingText(finding));
        item->setText(3, std::to_string(finding.range.offset));
        item->setToolTip(2, findingText(finding));
    }
}

const Finding *DiagnosticsPanel::findingAtRow(int row) const {
    const auto *item = tree_->topLevelItem(row);
    if (item == nullptr) {
        return nullptr;
    }
    const auto index = static_cast<std::size_t>(item->data(indexRole).toInt());
    return index < report_.findings.size() ? &report_.findings[index] : nullptr;
}

const Finding *DiagnosticsPanel::selectedFinding() const {
    const auto *item = tree_->currentItem();
    if (item == nullptr) {
        return nullptr;
    }
    const auto index = static_cast<std::size_t>(item->data(indexRole).toInt());
    return index < report_.findings.size() ? &report_.findings[index] : nullptr;
}

} // namespace eggbert
