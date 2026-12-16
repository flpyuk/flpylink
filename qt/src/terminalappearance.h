#pragma once

#include <QDialog>
#include <QFont>

class QCheckBox;
class QComboBox;
class QTermWidget;

// Frontend-only defaults. Neither terminal output nor a .remmina profile is a
// source of style names, font paths, sample text or configuration changes.
struct TerminalAppearance {
    QString scheme = QStringLiteral("BreezeModified");
    QString family; // Empty selects a verified fixed-pitch font at runtime.
    int points = 10;
    bool blink = true;

    static TerminalAppearance load();
    void save() const;
    QFont font() const;
    void apply(QTermWidget *terminal) const;
};

class TerminalAppearanceDialog final : public QDialog {
public:
    explicit TerminalAppearanceDialog(TerminalAppearance current, QWidget *parent);

    TerminalAppearance selection() const;
    bool useAsDefault() const;

private:
    void select(const TerminalAppearance &look);
    void updateSample();

    QComboBox *m_scheme;
    QComboBox *m_family;
    QComboBox *m_size;
    QCheckBox *m_blink;
    QCheckBox *m_default;
    QTermWidget *m_sample;
};
