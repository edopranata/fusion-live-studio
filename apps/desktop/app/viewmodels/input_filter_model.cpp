#include "input_filter_model.h"

#include "input_list_model.h"

namespace fusion::ui {

namespace {

// begin/endFilterChange came with Qt 6.9 (CI builds with 6.8); invalidateRowsFilter is
// deprecated since.
template <typename Change>
void changeFilter(InputFilterModel& model, Change change)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    model.beginRowsFilterChange();
    change();
    model.endRowsFilterChange();
#else
    change();
    model.invalidateRows();
#endif
}

} // namespace

InputFilterModel::InputFilterModel(QObject* parent) : QSortFilterProxyModel(parent)
{
    // Membership and the mini mark change through dataChanged: filtered again at once.
    setDynamicSortFilter(true);
    for (const auto signal : {&QAbstractItemModel::rowsInserted, &QAbstractItemModel::rowsRemoved}) {
        connect(this, signal, this, &InputFilterModel::countChanged);
    }
    connect(this, &QAbstractItemModel::modelReset, this, &InputFilterModel::countChanged);
    connect(this, &QAbstractItemModel::layoutChanged, this, &InputFilterModel::countChanged);
}

void InputFilterModel::setGroup(const QString& group)
{
    if (m_group == group) {
        return;
    }
    changeFilter(*this, [&]() { m_group = group; });
    emit groupChanged();
}

void InputFilterModel::setMini(bool mini)
{
    if (m_mini == mini) {
        return;
    }
    changeFilter(*this, [&]() { m_mini = mini; });
    emit miniChanged();
}

bool InputFilterModel::filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const
{
    const QModelIndex index = sourceModel()->index(sourceRow, 0, sourceParent);
    if (index.data(InputListModel::MiniRole).toBool() != m_mini) {
        return false;
    }
    return m_group.isEmpty() || index.data(InputListModel::GroupsRole).toStringList().contains(m_group);
}

} // namespace fusion::ui
