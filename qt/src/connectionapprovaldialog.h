#pragma once

#include <QDialog>

struct RemminaProfile;

class ConnectionApprovalDialog final : public QDialog {
    Q_OBJECT
public:
    explicit ConnectionApprovalDialog(const RemminaProfile &profile, bool globalAccess,
                                      QWidget *parent = nullptr);
};
