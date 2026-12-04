#include <apaflrec.h>
#include <apacmdln.h>
#include <f32file.h>
#include "track_format.h"

class CPatiRecognizer : public CApaFileRecognizerType
    {
private:
    TRecognizedType DoRecognizeFileL(RFs&, TUidType)
        {
        if (TrackFormat(*iFullFileName) == EUnsupported)
            return ENotRecognized;
        // Don't claim files unless the associated player is installed.
        TApaAppEntry app;
        if (iFileRecognizer->AppLocator()->GetAppEntryByUid(app, KPlayerUid) != KErrNone)
            return ENotRecognized;
        iAppUid = KPlayerUid;
        iRecognizedType = EDoc;
        return EDoc;
        }

    TThreadId RunL(TApaCommand, const TDesC*, const TDesC8*) const
        {
        TApaAppEntry app;
        User::LeaveIfError(iFileRecognizer->AppLocator()->GetAppEntryByUid(app, KPlayerUid));
        CApaCommandLine* command = CApaCommandLine::NewLC();
        command->SetLibraryNameL(app.iFullName);
        command->SetCommandL(EApaCommandOpen);
        command->SetDocumentNameL(*iFullFileName);
        const TThreadId id = AppRunL(*command);
        CleanupStack::PopAndDestroy();
        return id;
        }
    };

EXPORT_C CApaFileRecognizerType* CreateRecognizer()
    {
    return new CPatiRecognizer;
    }

GLDEF_C TInt E32Dll(TDllReason)
    {
    return KErrNone;
    }
