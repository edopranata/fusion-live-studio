#pragma once

#include <QQmlEngine>
#include <QSortFilterProxyModel>

namespace fusion::ui {

// The inputs one part of the Inputs panel shows: those of a group (all for an empty group
// id), either the full tiles or the small ones (inputs marked as done). Rows keep the order
// and the roles of the InputListModel it filters.
class InputFilterModel : public QSortFilterProxyModel {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QString group READ group WRITE setGroup NOTIFY groupChanged)
    Q_PROPERTY(bool mini READ mini WRITE setMini NOTIFY miniChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    explicit InputFilterModel(QObject* parent = nullptr);

    [[nodiscard]] const QString& group() const { return m_group; }
    void setGroup(const QString& group);
    [[nodiscard]] bool mini() const { return m_mini; }
    void setMini(bool mini);
    [[nodiscard]] int count() const { return rowCount(); }

    // For changeFilter (the protected filter-change calls of this Qt version).
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    void beginRowsFilterChange() { beginFilterChange(); }
    void endRowsFilterChange() { endFilterChange(QSortFilterProxyModel::Direction::Rows); }
#else
    void invalidateRows() { invalidateRowsFilter(); }
#endif

signals:
    void groupChanged();
    void miniChanged();
    void countChanged();

protected:
    [[nodiscard]] bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override;

private:
    QString m_group;
    bool m_mini = false;
};

} // namespace fusion::ui
