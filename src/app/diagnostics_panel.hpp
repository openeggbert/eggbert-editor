// SPDX-License-Identifier: GPL-3.0-only
#pragma once


#include "app/document_tab.hpp"
#include "base/signal.hpp"
#include "ui/containers.hpp"
#include "ui/controls.hpp"
#include "ui/tree_box.hpp"
#include "ui/widget.hpp"
#include "world/doctor.hpp"

namespace eggbert {

// World Doctor findings for the current document. Validation never changes
// the document; a fix is applied only through fixRequested.
class DiagnosticsPanel final : public ui::Column {
public:
    DiagnosticsPanel();

    void setTab(DocumentTab *tab);
    // Runs the complete audit for the tab's current bytes and profile.
    void validate();
    [[nodiscard]] const DoctorReport &report() const { return report_; }
    [[nodiscard]] ui::TreeBox *tree() const { return tree_; }
    [[nodiscard]] std::string summaryText() const;
    // Finding shown in a row of the (filtered) list; nullptr when out of range.
    [[nodiscard]] const Finding *findingAtRow(int row) const;
    [[nodiscard]] const Finding *selectedFinding() const;
    void setShown(Severity severity, bool shown);

public:
    Signal<int> findingActivated;
    Signal<int> fixRequested;

private:
    void rebuildList();
    ui::Guarded<DocumentTab> tab_;
    std::vector<Listening> following_;
    DoctorReport report_;
    ui::Label *summary_ = nullptr;
    ui::CheckBox *showErrors_ = nullptr;
    ui::CheckBox *showWarnings_ = nullptr;
    ui::CheckBox *showNotes_ = nullptr;
    ui::TreeBox *tree_ = nullptr;
    ui::Label *detail_ = nullptr;
    ui::Button *fixButton_ = nullptr;
};

// Plain-text list of the byte ranges that differ from the original or the
// saved bytes, with structural names and old/new bytes.
[[nodiscard]] std::string formatByteDifferences(const WorldDocument &document, bool againstOriginal);
// Description of a fix for confirmation: every byte range with old and new bytes.
[[nodiscard]] std::string formatFix(const WorldDocument &document, const DoctorFix &fix);

} // namespace eggbert
