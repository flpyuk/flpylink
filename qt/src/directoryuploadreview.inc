// Private native dialog for a user-initiated merge. The KIO planner is shared
// with directory jobs, but neither a file grant nor an MCP job ID is created.
namespace {
class DirectoryUploadModel final : public QAbstractTableModel {
public:
    using QAbstractTableModel::QAbstractTableModel;
    using Review = AgentUploadTreeJob::Review;

    void replace(Review plan)
    {
        beginResetModel();
        m_plan = std::move(plan);
        m_paths.clear();
        created = added = conflicts = 0;
        missingMetadata = overwrite = false;
        for (auto it = m_plan.cbegin(); it != m_plan.cend(); ++it) {
            if (it->directory && it->existing) continue;
            m_paths << it.key();
            if (it->directory) ++created;
            else if (!it->existing) ++added;
            else {
                ++conflicts;
                if (it->priorSize < 0 || it->priorModified < 0) missingMetadata = true;
            }
        }
        endResetModel();
    }

    void markExisting(bool replace)
    {
        overwrite = replace;
        if (!m_paths.isEmpty()) emit dataChanged(index(0, 1), index(int(m_paths.size()) - 1, 1));
    }

    const Review &plan() const { return m_plan; }
    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : int(m_paths.size()); }
    int columnCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : 3; }
    QVariant headerData(int i, Qt::Orientation o, int role) const override
    {
        if (role != Qt::DisplayRole || o != Qt::Horizontal) return {};
        if (i == 0) return tr("相对路径");
        return i == 1 ? tr("计划") : tr("本地大小");
    }

    QVariant data(const QModelIndex &index, int role) const override
    {
        if (!index.isValid() || index.row() >= m_paths.size()) return {};
        const auto &path = m_paths.at(index.row());
        const auto &row = m_plan.constFind(path).value();
        if (role == Qt::DecorationRole && !index.column())
            return WorkspaceIcons::icon(row.directory ? WorkspaceIcons::Glyph::Folder
                                                      : WorkspaceIcons::Glyph::Document);
        if (role == Qt::ToolTipRole) {
            const auto details = row.directory ? path : tr("%1 · %2").arg(path, QLocale().formattedDataSize(row.size));
            return QStringLiteral("<qt>%1</qt>").arg(details.toHtmlEscaped());
        }
        if (role != Qt::DisplayRole) return {};
        if (!index.column()) return path;
        if (index.column() == 2) return row.directory ? tr("—") : QLocale().formattedDataSize(row.size);
        if (row.directory) return tr("新建目录");
        if (!row.existing) return tr("新增");
        return overwrite ? tr("覆盖") : tr("保留远端");
    }

    int added = 0, created = 0, conflicts = 0;
    bool missingMetadata = false;

private:
    bool overwrite = false;
    QStringList m_paths;
    Review m_plan;
};

class DirectoryUploadReview final : public QDialog {
public:
    DirectoryUploadReview(QString source, QUrl target, AgentUploadTreeJob::Authenticate authenticate,
                          std::function<bool()> valid, QWidget *parent)
        : QDialog(parent), m_source(std::move(source)), m_target(std::move(target)),
          m_auth(std::move(authenticate)), m_valid(std::move(valid))
    {
        setObjectName(QStringLiteral("directoryUploadReview"));
        setWindowTitle(tr("上传目录内容"));
        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(18, 16, 18, 16);
        root->setSpacing(10);
        auto *title = new QLabel(tr("核对目录内容"), this);
        auto head = title->font();
        head.setPointSize(qMax(13, head.pointSize() + 2));
        head.setWeight(QFont::DemiBold);
        title->setFont(head);
        root->addWidget(title);
        auto *paths = new QFormLayout;
        const auto pathRow = [this, paths](const QString &label, const QString &path) {
            auto *field = new DirectoryAddress(path, this);
            field->setToolTip(QStringLiteral("<qt>%1</qt>").arg(path.toHtmlEscaped()));
            field->setReadOnly(true);
            field->setCursorPosition(0);
            paths->addRow(label, field);
        };
        pathRow(tr("本地"), m_source);
        pathRow(tr("目标"), m_target.toDisplayString(QUrl::RemoveUserInfo | QUrl::RemoveQuery |
                                                   QUrl::RemoveFragment));
        root->addLayout(paths);
        auto *scope = new QLabel(tr("不含外层文件夹和隐藏项。不会删除目标中的其他文件，也不会更改 AI 授权。"), this);
        scope->setWordWrap(true);
        root->addWidget(scope);
        m_filter = new QLineEdit(this);
        m_filter->setObjectName(QStringLiteral("reviewFilter"));
        m_filter->setPlaceholderText(tr("搜索路径 · 只筛选预览，上传按完整清单执行"));
        m_filter->setMaxLength(256);
        m_filter->setClearButtonEnabled(true);
        root->addWidget(m_filter);
        auto *view = m_table = new QTableView(this);
        view->setObjectName(QStringLiteral("reviewRows"));
        view->setAccessibleName(tr("目录上传计划"));
        view->setFrameShape(QFrame::NoFrame);
        view->verticalHeader()->hide();
        view->verticalHeader()->setDefaultSectionSize(qMax(33, fontMetrics().height() + 10));
        view->horizontalHeader()->setHighlightSections(false);
        view->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        view->setTextElideMode(Qt::ElideMiddle);
        view->setWordWrap(false);
        view->setSelectionBehavior(QAbstractItemView::SelectRows);
        view->setSelectionMode(QAbstractItemView::SingleSelection);
        view->setEditTriggers(QAbstractItemView::NoEditTriggers);
        view->setShowGrid(false);
        WorkspaceChrome::scrollBar(view->verticalScrollBar());
        view->horizontalHeader()->setStyleSheet(QStringLiteral(
            "QHeaderView::section { border: none; background: palette(alternate-base);"
            " color: palette(text); padding: 5px 8px; font-weight: 600; }"));
        m_model = new DirectoryUploadModel(this);
        auto *filtered = new QSortFilterProxyModel(this);
        filtered->setSourceModel(m_model);
        filtered->setFilterKeyColumn(0);
        filtered->setFilterCaseSensitivity(Qt::CaseInsensitive);
        connect(m_filter, &QLineEdit::textChanged, filtered, &QSortFilterProxyModel::setFilterFixedString);
        view->setModel(filtered);
        view->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        view->setColumnWidth(1, qMax(90, fontMetrics().height() * 5));
        view->setColumnWidth(2, qMax(110, fontMetrics().height() * 6));
        view->setMinimumHeight(view->verticalHeader()->defaultSectionSize() * 2 +
                               view->horizontalHeader()->sizeHint().height() + 6);
        root->addWidget(view, 1);
        m_overwrite = new DialogChrome::Check(tr("覆盖已有文件"), this);
        m_overwrite->setObjectName(QStringLiteral("reviewOverwrite"));
        root->addWidget(m_overwrite);
        m_status = new QLabel(this);
        m_status->setObjectName(QStringLiteral("reviewStatus"));
        m_status->setTextFormat(Qt::PlainText);
        m_status->setWordWrap(true);
        m_status->setMinimumHeight(fontMetrics().height() * 2 + 4);
        root->addWidget(m_status);
        auto *buttons = new QHBoxLayout;
        const auto button = [this, buttons](const QString &text, const char *name, bool primary = false) {
            auto *b = new QPushButton(text, this);
            b->setObjectName(QString::fromLatin1(name));
            b->setAutoDefault(false);
            DialogChrome::button(b, primary);
            buttons->addWidget(b);
            return b;
        };
        m_refresh = button(tr("重新核对"), "reviewRefresh");
        buttons->addStretch();
        m_cancel = button(tr("取消"), "reviewCancel");
        m_apply = button(tr("开始上传"), "reviewApply", true);
        root->addLayout(buttons);
        DialogChrome::fields(this);
        connect(m_refresh, &QPushButton::clicked, this, [this] { begin(true); });
        connect(m_cancel, &QPushButton::clicked, this, &DirectoryUploadReview::reject);
        connect(m_overwrite, &QCheckBox::toggled, this, [this](bool on) {
            m_model->markExisting(on);
            if (m_ready) describe();
        });
        connect(m_apply, &QPushButton::clicked, this, [this] { if (m_ready) begin(false); });
        connect(&m_poll, &QTimer::timeout, this, [this] { progress(); });
        m_poll.setInterval(250);
        resize(710, 570);
        m_filter->setFocus();
        begin(true);
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QDialog::resizeEvent(event);
        m_table->setColumnHidden(2, width() < qMax(535, fontMetrics().height() * 23));
    }

    ~DirectoryUploadReview() override { stop(); }
    bool wroteFiles() const { return m_wrote; }

    void reject() override
    {
        if (m_job && !m_preview) {
            const auto stats = m_job->snapshot();
            stop();
            finish(stats, tr("已停止，已完成的更改不会撤回"));
            return;
        }
        stop();
        QDialog::reject();
    }

private:
    QString m_source;
    QUrl m_target;
    AgentUploadTreeJob::Authenticate m_auth;
    std::function<bool()> m_valid;
    QPointer<AgentUploadTreeJob> m_job;
    DirectoryUploadModel *m_model;
    QTableView *m_table;
    QLineEdit *m_filter;
    QCheckBox *m_overwrite;
    QLabel *m_status;
    QPushButton *m_apply, *m_cancel, *m_refresh;
    QTimer m_poll;
    bool m_ready = false, m_preview = true, m_wrote = false;

    void stop()
    {
        m_poll.stop();
        if (m_job) m_job->kill(KJob::Quietly);
        m_job = nullptr;
    }

    void describe()
    {
        const bool replace = m_overwrite->isChecked();
        m_status->setText(tr("新增文件 %1  ·  新建目录 %2  ·  %3 %4")
            .arg(m_model->added).arg(m_model->created)
            .arg(replace ? tr("覆盖") : tr("保留远端")).arg(m_model->conflicts)
            + (m_model->missingMetadata ? tr("\n远端缺少大小或修改时间，不能覆盖。")
               : replace ? tr("\n覆盖不可撤销。上传前会重新核对清单，但不会锁定远端。")
                         : tr("\n仅预览，尚未写入。")));
        m_apply->setText(replace ? tr("上传并覆盖") : tr("开始上传"));
        m_apply->setEnabled(m_model->created || m_model->added || (replace && m_model->conflicts));
    }

    void progress()
    {
        if (!m_job) return;
        const auto row = m_job->snapshot();
        if (m_preview) m_status->setText(tr("核对中，未写入  ·  已发现 %1 个文件").arg(row["files_total"].toInt()));
        else if (row["phase"] == QStringLiteral("scanning") || row["phase"] == QStringLiteral("preflighting"))
            m_status->setText(tr("正在重新核对源目录和目标目录，尚未写入。"));
        else m_status->setText(tr("已上传 %1  ·  传输中 %2  ·  已创建目录 %3  ·  错误 %4")
            .arg(row["files_uploaded"].toInt()).arg(row["files_in_flight"].toInt())
            .arg(row["folders_created"].toInt()).arg(row["errors_total"].toInt()));
    }

    void finish(const QJsonObject &row, const QString &status)
    {
        m_poll.stop();
        m_ready = false;
        m_refresh->setEnabled(true);
        m_overwrite->setEnabled(false);
        m_apply->setEnabled(false);
        m_cancel->setText(tr("关闭"));
        const int written = row["files_uploaded"].toInt(), mkdirs = row["folders_created"].toInt();
        m_wrote |= written || mkdirs;
        m_status->setText(status + tr("\n已上传 %1  ·  新建目录 %2  ·  保留远端 %3  ·  错误 %4")
            .arg(written).arg(mkdirs).arg(row["files_skipped_existing"].toInt())
            .arg(row["errors_total"].toInt()));
    }

    void begin(bool preview)
    {
        if (m_job) return;
        m_ready = false;
        m_preview = preview;
        if (preview) {
            m_filter->clear();
            m_overwrite->setChecked(false);
            m_model->replace({});
        }
        m_apply->setEnabled(false);
        m_refresh->setEnabled(false);
        m_overwrite->setEnabled(false);
        m_cancel->setText(preview ? tr("取消") : tr("停止上传"));
        if (!m_valid()) {
            finish({}, tr("目录已改变或标签页忙，请关闭后重试。"));
            return;
        }
        const auto verify = [root = m_source](const QString &file) {
            return validateScopedLocalPath(root, file, true);
        };
        auto *job = new AgentUploadTreeJob(m_source, m_target, {}, preview,
                                           m_overwrite->isChecked(), verify, m_auth, this);
        job->requireReview(m_model->plan(), m_valid);
        m_job = job;
        connect(job, &KJob::result, this, [this, job](KJob *) {
            if (m_job != job) return;
            m_job = nullptr;
            m_poll.stop();
            const auto stats = job->snapshot();
            if (job->changedSinceReview())
                return finish(stats, tr("清单已变化，未写入。请重新核对。"));
            if (stats["errors_total"].toInt()) {
                const auto issues = stats["error_samples"].toArray();
                const auto path = issues.isEmpty() ? QString() : issues.first().toObject()["path"].toString();
                return finish(stats, tr("无法处理 %1，请检查权限、符号链接和文件类型。").arg(path.left(128)));
            }
            if (!m_preview) return finish(stats, tr("本次上传已结束。"));
            m_model->replace(job->review());
            m_ready = true;
            m_refresh->setEnabled(true);
            m_overwrite->setEnabled(!m_model->missingMetadata && m_model->conflicts > 0);
            m_overwrite->setText(tr("覆盖 %1 个已有文件").arg(m_model->conflicts));
            describe();
        });
        // Use the job as the timer context; the timeout cannot affect a later batch.
        QTimer::singleShot(30 * 60 * 1000, job, [this, job] {
            if (m_job != job) return;
            const auto row = job->snapshot();
            stop();
            finish(row, tr("操作超时，已完成的更改不会撤回。"));
        });
        job->start();
        m_poll.start();
        progress();
    }
};
}
