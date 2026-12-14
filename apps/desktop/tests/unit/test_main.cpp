#include <QCoreApplication>

#include <gtest/gtest.h>

// Qt SQL plugins and QStandardPaths need a QCoreApplication instance.
int main(int argc, char** argv)
{
    ::testing::InitGoogleTest(&argc, argv);
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("FusionLiveStudioTests"));
    return RUN_ALL_TESTS();
}
