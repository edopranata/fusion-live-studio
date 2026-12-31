#include "document/pdf_file.h"

#include <QFile>

namespace fusion::document {

QPdfDocument::Error loadPdf(QPdfDocument& document, QBuffer& data, const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return QPdfDocument::Error::FileNotFound;
    }
    data.close();
    data.setData(file.readAll());
    file.close();
    if (!data.open(QIODevice::ReadOnly)) {
        return QPdfDocument::Error::Unknown;
    }
    document.load(&data); // a device that is not sequential is read at once
    return document.error();
}

} // namespace fusion::document
