// SPDX-License-Identifier: GPL-3.0-only
#include "app/campaign_dialog.hpp"

#include "app/catalog_texts.hpp"
#include "base/translation.hpp"
#include "ui/containers.hpp"
#include "ui/controls.hpp"
#include "ui/dialog.hpp"
#include "ui/theme.hpp"
#include "ui/tree_box.hpp"

namespace eggbert {

namespace {

Phrase tr(std::string_view text, int count = -1) {
    return translate("eggbert::CampaignDialog", text, count);
}

constexpr int numberRole = 0;
constexpr int presentRole = 1;
constexpr int needsSignRole = 2;
constexpr int missionRole = 3;

} // namespace

CampaignDialog::CampaignDialog(const CampaignPlan &plan, const StringList &findings,
                               ui::Window *owner)
    : ui::Dialog(owner), plan_(plan) {
    setWindowTitle(tr("Campaign Builder"));
    auto *column = layout();

    int hubs = 0;
    int missions = 0;
    for (const auto &hub : plan_.hubs) {
        hubs += hub.present ? 1 : 0;
        for (const auto &mission : hub.missions) {
            missions += mission.present ? 1 : 0;
        }
    }
    auto *summary = column->make<ui::Label>(tr("This game's campaign holds up to %1 hubs (worlds 10 to %2) with %3 missions each. "
           "Here: %4 hub(s) and %5 mission(s). World 1 has %6 barrier(s); the game opens one "
           "for every hub that is won.")
            .arg(plan_.shape.hubCount)
            .arg(plan_.shape.hubCount * 10)
            .arg(plan_.shape.missionsPerHub)
            .arg(hubs)
            .arg(missions)
            .arg(plan_.barriers));
    summary->setObjectName("campaignSummary");
    summary->setWordWrap(true);

    tree_ = column->makeStretched<ui::TreeBox>();
    tree_->setObjectName("campaignTree");
    tree_->setAccessibleName(tr("Worlds of the campaign"));
    tree_->setHeaderLabels({tr("World"), tr("State"), tr("What it has and needs")});
    tree_->setColumnModes(ui::TreeBox::Width::contents);
    tree_->setColumnMode(2, ui::TreeBox::Width::rest);
    const auto row = [&](ui::TreeItem *parentItem, int number, const std::string &name,
                         bool present, const StringList &notes, bool needsSign, bool mission) {
        auto *item = parentItem != nullptr ? parentItem->addChild({})
                                           : tree_->addItem();
        item->setText(0, tr("World %1 - %2").arg(number).arg(name));
        item->setText(1, present ? tr("present") : tr("free"));
        item->setText(2, notes.join("; "));
        item->setToolTip(2, item->text(2));
        item->setData(numberRole, number);
        item->setData(presentRole, present);
        item->setData(needsSignRole, needsSign);
        item->setData(missionRole, mission);
        if (!present) {
            item->setColour(palette().disabledText);
        }
        return item;
    };
    row(nullptr, 1, catalogText(worldRoleName(WorldRole::start)), plan_.firstWorld,
        plan_.firstWorld ? StringList() : StringList{tr("the game starts every campaign here")},
        false, false);
    for (std::size_t index = 0; index < plan_.hubs.size(); ++index) {
        const auto &hub = plan_.hubs[index];
        StringList notes;
        bool needsSign = false;
        if (hub.present) {
            if (!hub.signInFirstWorld) {
                notes << tr("no sign in world 1 leads here");
                needsSign = plan_.firstWorld;
            }
            int keys = 0;
            int present = 0;
            for (const auto &mission : hub.missions) {
                keys += mission.hasKey ? 1 : 0;
                present += mission.present ? 1 : 0;
            }
            notes << tr("%1 of %2 missions").arg(present).arg(hub.missions.size());
            if (present != 0 && keys == 0) {
                notes << tr("no mission ends with the key");
            }
        } else if (hub.signInFirstWorld) {
            notes << tr("world 1 has a sign leading here");
        }
        auto *hubItem = row(nullptr, hub.number,
                            tr("hub %1").arg(static_cast<int>(index) + 1), hub.present, notes,
                            needsSign, false);
        for (std::size_t slot = 0; slot < hub.missions.size(); ++slot) {
            const auto &mission = hub.missions[slot];
            StringList missionNotes;
            bool missionNeedsSign = false;
            if (mission.present) {
                missionNotes << (mission.hasKey ? tr("ends with the key (completes the hub)")
                                 : mission.hasGoal ? tr("ends with the goal")
                                                   : tr("has neither goal nor key"));
                if (!mission.signInHub) {
                    missionNotes << tr("no sign in the hub leads here");
                    missionNeedsSign = hub.present;
                } else if (slot != 0 && !mission.doorInHub) {
                    missionNotes << tr("its sign has no door: open from the start");
                }
            } else if (mission.signInHub) {
                missionNotes << tr("the hub has a sign leading here");
            }
            row(hubItem, mission.number, tr("mission %1").arg(static_cast<int>(slot) + 1),
                mission.present, missionNotes, missionNeedsSign, true);
        }
        hubItem->setExpanded(hub.present);
    }
    row(nullptr, plan_.shape.finale, catalogText(worldRoleName(WorldRole::finale)), plan_.finale,
        plan_.finale ? StringList{}
                     : StringList{tr("the game enters it after world 1 is won")},
        false, false);

    auto *checks = column->make<ui::TextBox>();
    checks->setObjectName("campaignFindings");
    checks->setAccessibleName(tr("What the checks found"));
    checks->setReadOnly(true);
    checks->setText(findings.empty() ? tr("The checks found nothing to report.")
                                            : findings.join("\n"));
    checks->setMaximumHeight(130);

    hint_ = column->make<ui::Label>();
    hint_->setObjectName("campaignHint");
    hint_->setWordWrap(true);

    auto *buttons = column->make<ui::Row>();
    open_ = buttons->make<ui::Button>(tr("Open"));
    open_->setObjectName("campaignOpen");
    create_ = buttons->make<ui::Button>(tr("Create World Here"));
    create_->setObjectName("campaignCreate");
    createKey_ = buttons->make<ui::Button>(tr("Create Mission with the Key"));
    createKey_->setObjectName("campaignCreateKey");
    createKey_->setToolTip(tr("The mission that completes its hub: it ends with the key instead "
                              "of the goal. A hub needs one."));
    sign_ = buttons->make<ui::Button>(tr("Place Its Sign..."));
    sign_->setObjectName("campaignSign");
    sign_->setToolTip(tr("Opens the world that leads to this one with the sign ready to place: "
                         "click where it goes."));
    buttons->addStretch();
    buttons->make<ui::ButtonBox>(std::vector{ui::Standard::close})->rejected.connect(
        [this] { reject(); });

    open_->clicked.connect([this] { finish(CampaignRequest::open); });
    create_->clicked.connect([this] { finish(CampaignRequest::create); });
    createKey_->clicked.connect([this] { finish(CampaignRequest::createWithKey); });
    sign_->clicked.connect([this] { finish(CampaignRequest::placeSign); });
    tree_->currentItemChanged.connect([this] { updateButtons(); });
    tree_->itemActivated.connect([this](ui::TreeItem *item) {
        if (item != nullptr && item->data(presentRole).toBool()) {
            finish(CampaignRequest::open);
        }
    });
    updateButtons();
    resize(820, 640);
}

bool CampaignDialog::selectWorld(int number) {
    auto *item = tree_->find(
        [&](const ui::TreeItem &each) { return each.data(numberRole).toInt() == number; });
    if (item != nullptr) {
        tree_->setCurrentItem(item);
    }
    return item != nullptr;
}

void CampaignDialog::updateButtons() {
    const auto *item = tree_->currentItem();
    const bool chosen = item != nullptr;
    const bool present = chosen && item->data(presentRole).toBool();
    const bool mission = chosen && item->data(missionRole).toBool();
    const int number = chosen ? item->data(numberRole).toInt() : 0;
    // World 1 and the final world are ordinary worlds made with New World.
    const bool place = chosen && number != 1 && number != plan_.shape.finale;
    open_->setEnabled(present);
    create_->setEnabled(place && !present);
    createKey_->setEnabled(place && !present && mission);
    sign_->setEnabled(present && item->data(needsSignRole).toBool());
    hint_->setText(!chosen ? tr("Choose a world: one that is present can be opened, a free "
                                "number can get a new world.")
                   : !present && place
                         ? (mission ? tr("A new mission starts as the game's own editor starts "
                                         "one. Its sign for the hub is then offered for placing.")
                                    : tr("A new hub starts as an empty platform. Its sign for "
                                         "world 1 is then offered for placing."))
                         : std::string());
}

void CampaignDialog::finish(CampaignRequest::Kind kind) {
    const auto *item = tree_->currentItem();
    if (item == nullptr) {
        return;
    }
    request_ = CampaignRequest{kind, item->data(numberRole).toInt()};
    accept();
}

} // namespace eggbert
