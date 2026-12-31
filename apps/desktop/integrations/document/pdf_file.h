#pragma once

#include <QBuffer>
#include <QPdfDocument>
#include <QString>

namespace fusion::document {

// Opens a PDF from a copy of the file in memory: the file itself is not kept open. On
// Windows an open file cannot be replaced or deleted, so a presentation converted again (on
// Reload) could not take the place of the PDF on air (user's computer 2027-01-01,
// PresentationInputTest.ANoticeIsShownAndReloadConvertsAgain: "cannot be stored"), and the
// user could not save a PDF shown by Fusion. `data` must outlive `document`'s use of it.
QPdfDocument::Error loadPdf(QPdfDocument& document, QBuffer& data, const QString& path);

} // namespace fusion::document
