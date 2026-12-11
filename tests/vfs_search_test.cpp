#include "vfs_window.hpp"

#include <gtest/gtest.h>
#include <QApplication>
#include <QComboBox>
#include <QInputDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QSplitter>
#include <QTest>
#include <QTimer>
#include <QTreeWidget>

#include <algorithm>

namespace {

void open_demo(QComboBox& selector) {

    QTimer::singleShot(0, &selector, [] {
        auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        dialog->accept();
    });
    selector.setCurrentIndex(1);
}

}

TEST(vfs_search, dragging_the_divider_gives_more_height_to_the_tree) {

    vfs_window window;
    window.show();
    QApplication::processEvents();
    auto* splitter = window.findChild<QSplitter*>();
    auto* tree = window.findChild<QTreeWidget*>();
    auto* results = window.findChild<QListWidget*>();
    ASSERT_TRUE(splitter && tree && results);
    auto* handle = splitter->handle(1);
    ASSERT_TRUE(handle);
    auto start = handle->rect().center();
    auto tree_height = tree->height();
    auto results_height = results->height();

    QTest::mousePress(handle, Qt::LeftButton, Qt::NoModifier, start);
    QTest::mouseMove(handle, start + QPoint(0, 40));
    QTest::mouseRelease(handle, Qt::LeftButton);

    EXPECT_GT(tree->height(), tree_height);
    EXPECT_LT(results->height(), results_height);
}

TEST(vfs_search, space_opens_the_parent_and_selects_the_matching_file) {

    vfs_window window;
    window.show();
    auto* system = window.findChild<QComboBox*>("file_system");
    auto* query = window.findChild<QLineEdit*>("search_query");
    auto* mode = window.findChild<QComboBox*>("search_mode");
    auto* results = window.findChild<QListWidget*>();
    auto* tree = window.findChild<QTreeWidget*>();
    ASSERT_TRUE(system && query && mode && results && tree);

    open_demo(*system);
    mode->setCurrentIndex(1);
    query->setText("file-");
    QTest::keyClick(query, Qt::Key_Return);
    ASSERT_TRUE(results->currentItem());
    auto path = results->currentItem()->text();

    QTest::keyClick(results, Qt::Key_Space);
    ASSERT_TRUE(tree->currentItem());
    EXPECT_EQ(tree->currentItem()->text(0), path.section('/', -1));
    EXPECT_EQ(tree->currentItem()->parent(), tree->topLevelItem(0));
}

TEST(vfs_search, tab_wraps_to_the_first_completion_and_right_accepts_it) {

    vfs_window window;
    window.show();
    auto* system = window.findChild<QComboBox*>("file_system");
    auto* path = window.findChild<QLineEdit*>("virtual_path");
    ASSERT_TRUE(system && path);
    open_demo(*system);
    path->setText("/");
    path->setFocus();

    QTest::keyClick(path, Qt::Key_Tab);
    auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
    ASSERT_TRUE(menu);
    auto choices = menu->actions();
    ASSERT_GT(choices.size(), 1);
    auto first_path = choices.first()->text();
    for (auto* choice : choices) {
        EXPECT_EQ(menu->activeAction(), choice);
        QTest::keyClick(menu, Qt::Key_Tab);
    }

    QTest::keyClick(menu, Qt::Key_Right);
    EXPECT_EQ(path->text(), first_path);
}

TEST(vfs_search, both_indexes_list_matching_paths_in_order) {

    vfs_window window;
    auto* system = window.findChild<QComboBox*>("file_system");
    auto* index = window.findChild<QComboBox*>("search_index");
    auto* mode = window.findChild<QComboBox*>("search_mode");
    auto* query = window.findChild<QLineEdit*>("search_query");
    auto* results = window.findChild<QListWidget*>();
    auto* tree = window.findChild<QTreeWidget*>();
    ASSERT_TRUE(system && index && mode && query && results && tree);
    open_demo(*system);

    array_sequence<std::string> expected;
    for (QTreeWidgetItemIterator it(tree); *it; ++it) {
        if (!(*it)->text(0).startsWith("file-")) continue;

        QString path;
        for (auto* item = *it; item->parent(); item = item->parent()) {
            path.prepend("/" + item->text(0));
        }
        expected.append(path.toStdString());
    }
    ASSERT_GT(expected.size(), 1u);
    std::sort(expected.begin(), expected.end());

    mode->setCurrentIndex(1);
    query->setText("file-");
    for (auto choice : {0, 1}) {
        index->setCurrentIndex(choice);
        QTest::keyClick(query, Qt::Key_Return);
        ASSERT_EQ(results->count(), static_cast<int>(expected.size()));
        for (int row = 0; row < results->count(); ++row) {
            EXPECT_EQ(results->item(row)->text().toStdString(), expected[row]);
        }
    }
}

TEST(vfs_search, exact_directory_result_opens_as_current_directory) {

    vfs_window window;
    auto* system = window.findChild<QComboBox*>("file_system");
    auto* query = window.findChild<QLineEdit*>("search_query");
    auto* tree = window.findChild<QTreeWidget*>();
    auto* results = window.findChild<QListWidget*>();
    ASSERT_TRUE(system && query && tree && results);
    open_demo(*system);
    auto* root = tree->topLevelItem(0);
    ASSERT_TRUE(root);
    QString name;
    for (int i = 0; i < root->childCount(); ++i) {
        name = root->child(i)->text(0);
        if (name.startsWith("dir-")) break;
    }
    ASSERT_TRUE(name.startsWith("dir-"));

    query->setText(name + "/");
    QTest::keyClick(query, Qt::Key_Return);
    ASSERT_TRUE(results->currentItem());
    QTest::keyClick(results, Qt::Key_Space);
    ASSERT_TRUE(tree->currentItem());
    EXPECT_EQ(tree->currentItem(), tree->topLevelItem(0));
    EXPECT_EQ(tree->currentItem()->text(0), name);
}

int main(int argc, char** argv) {

    testing::InitGoogleTest(&argc, argv);
    QApplication app(argc, argv);

    return RUN_ALL_TESTS();
}
