#pragma once
// The page layout panel (Layout ▾ over the page view) and the choice for a section that comes
// back later, which the PDF export shows too. Both read and write PageLayoutSettings.

#include <QWidget>

class QButtonGroup;
class QCheckBox;

namespace fl::ui {

// What Compact does with a section that comes back later (not right away): three cards with a
// small sketch each - print it in full, print it with a "= bars 9-12" label, or point back with
// one short "play bars 9-12" bar. The values are PageLayoutSettings::earlierSections.
class ReturnChoice : public QWidget {
    Q_OBJECT
public:
    explicit ReturnChoice(QWidget* parent = nullptr);
    int value() const;
    void setValue(int v);
    static QString title(int v);
    // The card for a value, for the smoke tests (its centre is where to click).
    QWidget* card(int v) const;
signals:
    void changed(int value);

private:
    QButtonGroup* group_;
};

// Compact, what it does with sections that come back, bars per row and note values. It sits in
// the Layout menu as a QWidgetAction, so it stays open while you choose and the page changes
// behind it. Every change is saved at once; changed() follows.
class LayoutPanel : public QWidget {
    Q_OBJECT
public:
    explicit LayoutPanel(QWidget* parent = nullptr);
    void sync();  // from the saved settings (call before showing)
    ReturnChoice* returnChoice() const { return returns_; }
signals:
    void changed();

private:
    void save();

    QCheckBox* compact_;
    ReturnChoice* returns_;
    QButtonGroup* perRow_;
    QCheckBox* rhythm_;
    bool syncing_ = false;
};

}  // namespace fl::ui
