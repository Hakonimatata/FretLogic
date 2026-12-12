#pragma once
// View > Theme and accent colour: every theme as a small picture of the window in its own
// colours, a row of accent colours to pick from and a few real controls in the result.
// Every click applies at once; the dialog stays open beside the window.

#include <QDialog>
#include <vector>

class QHBoxLayout;
class QLabel;

namespace fl::ui {

class ThemeCard;
class AccentSwatch;

class ThemeDialog : public QDialog {
    Q_OBJECT
public:
    explicit ThemeDialog(QWidget* parent = nullptr);

private:
    void refresh();  // after any theme or accent change
    void rebuildSwatches();
    void pickCustom();

    std::vector<ThemeCard*> cards_;
    std::vector<AccentSwatch*> swatches_;
    QHBoxLayout* swatchRow_ = nullptr;
    QLabel* accentName_ = nullptr;
};

}  // namespace fl::ui
