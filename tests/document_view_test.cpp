// SPDX-License-Identifier: GPL-3.0-only
#include "ui/controls.hpp"
#include "ui/document_view.hpp"

#include "check.hpp"
#include "desk.hpp"

using namespace eggbert;
using namespace eggbert::test;

int main() {
    Desk desk("document-view-test");
    const auto view = std::make_shared<ui::DocumentView>();
    cnaui::stage::Stage stage;
    stage.initOwner(&desk.stage());
    stage.setScene(std::make_shared<cnaui::scene::Scene>(view, 300, 200));
    desk.stage().setScene(std::make_shared<cnaui::scene::Scene>(std::make_shared<ui::Column>()));
    desk.stage().show();
    stage.show();
    desk.settle();

    // Plain text: long lines go on in the next line, and what is copied is
    // the text as it was.
    const std::string text = "short\n\n    indented and much too long for a line of this narrow window\n"
                             "/a/path/without/any/space/that/is/also/much/too/long/\xC5\xBElu\xC5\xA5ou\xC4\x8Dk\xC3\xBD\n"
                             "end";
    view->setPlainText(text);
    desk.settle();
    CHECK(view->horizontalBar() == nullptr || !view->horizontalBar()->isVisible());
    view->selectAll();
    CHECK_EQ(view->selectedText(), text);
    CHECK(view->toPlainText().starts_with("short\n\n    indented"));
    view->setPlainText({});
    view->selectAll();
    CHECK(view->selectedText().empty() && view->toPlainText().empty());

    // Code within a formatted text keeps its lines whole.
    view->setMarkdown("# Title\n\nSome *words* here.\n\n```\n" + std::string(90, 'x') + "\n```\n");
    desk.settle();
    CHECK(view->horizontalBar()->isVisible());
    CHECK(view->toPlainText().contains(std::string(90, 'x') + "\n"));

    // Other text fields of several lines wrap as well.
    CHECK(ui::TextBox("text").isWrapText());
    return finish("document_view");
}
