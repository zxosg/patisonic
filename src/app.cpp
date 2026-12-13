#include "shuffle.h"
#include <coemain.h>
#include <coecntrl.h>
#include <eikapp.h>
#include <eikappui.h>
#include <eikdoc.h>
#include <eikcfdlg.h>
#include <eikfsel.h>
#include <eikdialg.hrh>
#include <eikbtpan.h>
#include <eiklbbut.h>
#include <eikedwin.h>
#include <eikmfne.h>
#include <eikmenup.h>
#include <eikmenu.hrh>
#include <eiktxlbx.h>
#include <eiktxlbm.h>
#include <eiklbo.h>
#include <eiksbfrm.h>
#include "netbook.rsg"
#include <eikenv.h>
#include <eiklabel.h>
#include <eikcmbut.h>
#include <eikon.rsg>
#include <eikcmds.hrh>
#include "commands.hrh"
#include "playback.h"
#include "vtx_engine.h"


class CMusicUi;
class CPlayerOverlay;
static void FormatClock(TInt aSeconds, TBuf<16>& aText);

// Values use explicit window coordinates and the same baseline as captions.
class CFieldValue : public CCoeControl
    {
public:
    CFieldValue() : iFont(0), iBaseline(0), iBackground(255,255,255), iAlign(CGraphicsContext::ELeft) {}
    void SetFont(const CFont* font) { iFont = font; }
    void SetTextL(const TDesC& text) { iText.Copy(text.Left(Min(text.Length(), iText.MaxLength()))); }
    void SetFieldL(const TRect& box, TInt baseline, TRgb background,
                   CGraphicsContext::TTextAlign align = CGraphicsContext::ELeft)
        {
        iBaseline = baseline;
        iBackground = background;
        iAlign = align;
        SetRectL(box);
        }
    void Paint(CWindowGc& gc) const
        {
        if (!iFont) return;
        gc.SetPenStyle(CGraphicsContext::ENullPen);
        gc.SetBrushStyle(CGraphicsContext::ESolidBrush);
        gc.SetBrushColor(iBackground);
        gc.DrawRect(Rect());
        gc.SetBrushStyle(CGraphicsContext::ENullBrush);
        gc.SetPenStyle(CGraphicsContext::ESolidPen);
        gc.SetPenColor(TRgb(0,0,0));
        gc.UseFont(iFont);
        gc.DrawText(iText, Rect(), iBaseline - Rect().iTl.iY, iAlign, 1);
        gc.DiscardFont();
        }
private:
    void Draw(const TRect&) const { Paint(SystemGc()); }
    const CFont* iFont;
    TInt iBaseline;
    TRgb iBackground;
    CGraphicsContext::TTextAlign iAlign;
    TBuf<96> iText;
    };

class CLevelMeter : public CCoeControl
    {
public:
    CLevelMeter() : iMaster(0), iChannelCount(0)
        { for (TInt i = 0; i < 4; ++i) iChannel[i] = 0; }
    void ConstructL(const CCoeControl& aParent);
    void SetLevels(TInt aOutput, const TInt* aChannels, TInt aCount);
    void Paint(CWindowGc& aGc) const;
private:
    void Draw(const TRect& aRect) const;
    TInt iMaster;
    TInt iChannel[4];
    TInt iChannelCount;
    };

class CMusicView : public CCoeControl, public MCoeControlObserver
    {
public:
    explicit CMusicView(CMusicUi& aUi) : iDragging(EFalse), iClosePressed(EFalse), iUi(aUi),
        iMixer(0), iFilter(0), iShuffleText(0), iVolumeText(0), iTime(0), iTotal(0),
        iTrack(0), iFormat(0), iStatus(0), iMeter(0), iSmallFont(0), iCaptionFont(0), iTitleFont(0),
        iLastVolume(-1), iLastOutput(-1), iLastPlaying(-1)
        { for (TInt i = 0; i < 5; ++i) iButtons[i] = 0; }
    void ConstructL(const TRect& aRect);
    ~CMusicView();
    void RefreshL();
    void PaintOverlay(CWindowGc& aGc) const;
private:
    void Draw(const TRect& aRect) const;
    void PaintPanel(CWindowGc& aGc) const;
    void HandlePointerEventL(const TPointerEvent& aEvent);
    TKeyResponse OfferKeyEventL(const TKeyEvent& aKey, TEventCode aType);
    TInt CountComponentControls() const;
    CCoeControl* ComponentControl(TInt aIndex) const;
    void HandleControlEventL(CCoeControl* aControl, TCoeEvent aEvent);
    void SizeChanged();
    void LayoutControls();
    TInt GridY(TInt aY) const;
    TInt RowBaseline(TInt aTop) const;
    TInt StatusLeft() const;
    TInt MixerColumn(TInt aIndex) const;
    TRect GridRect(TInt aLeft, TInt aTop, TInt aRight, TInt aBottom) const;
    TBool iDragging;
    TBool iClosePressed;
    TPoint iDragGrabOffset;
    CMusicUi& iUi;
    CFieldValue* iMixer;
    CFieldValue* iFilter;
    CFieldValue* iShuffleText;
    TBuf<8> iLastShuffle;
    CFieldValue* iVolumeText;
    CFieldValue* iTime;
    CFieldValue* iTotal;
    CFieldValue* iTrack;
    CFieldValue* iFormat;
    CFieldValue* iStatus;
    CLevelMeter* iMeter;
    CFont* iSmallFont;
    CFont* iCaptionFont;
    CFont* iTitleFont;
    CEikCommandButton* iButtons[5];
    TBuf<32> iLastMixer;
    TBuf<16> iLastFilter;
    TBuf<16> iLastTime;
    TBuf<16> iLastTotal;
    TBuf<12> iLastFormat;
    TFileName iLastTrack;
    TBuf<96> iLastStatus;
    TInt iLastVolume;
    TInt iLastOutput;
    TInt iLastPlaying;
    };

class CMusicUi : public CEikAppUi
    {
public:
    CMusicUi() : iView(0), iOverlay(0), iAlwaysOnTop(EFalse), iMuted(EFalse), iPreMuteVolume(0),
                 iPoll(0), iQueue(0), iQueueIndex(0),
                 iStacked(EFalse), iClosing(EFalse), iWorkerActive(EFalse),
                 iNavigateOnStop(EFalse), iShuffle(EFalse), iClosePolls(0),
                 iPlaylistRow(-1), iPlaylistTop(-1) {}
    void ConstructL();
    ~CMusicUi();
    void HandleCommandL(TInt aCommand);
    void ActivateFloatingPlayer();
    const TDesC& Track() const { return iTrack; }
    const TDesC& Status() const { return iStatus; }
    TInt Volume() const { return iState.Percent(); }
    TInt Elapsed() const { return iState.iElapsedSeconds; }
    TInt Total() const { return iState.iTotalSeconds; }
    TBool Shuffle() const { return iShuffle; }
    TBool Filtered() const { return iState.iFiltered; }
    TTrackFormat Format() const { return TrackFormat(iTrack); }
    TInt ChannelLevel(TInt aChannel) const { return iState.iChannelLevel[aChannel]; }
    TInt ChannelCount() const { return Format() == EMod ? 4 : (iTrack.Length() ? 3 : 0); }
    // A default RThread refers to the current thread on ER5.
    TBool Active() const { return iWorkerActive; }
    TBool WantsPause() const { return iState.iAction == EPauseAudio; }
private:
    static TInt PollThread(TAny* aSelf);
    void Update();
    void OpenL();
    TBool ProcessCommandParametersL(TApaCommand aCommand, TFileName& aPath, const TDesC8& aTail);
    void OpenFileL(const TDesC& aPath);
    TBool LoadTrackL(const TDesC& aPath);
    void LoadSettings();
    void SaveSettings();
    void ShowPsgProperties();
    void RestorePlaylistL(RFile& aFile);
    TInt SavePlaylist(RFile& aFile) const;
    void ResetPlaylistPosition();
    void PlaylistL();
    void EditPlaylistL();
    void SearchPlaylistL();
    void DynInitMenuPaneL(TInt aResourceId, CEikMenuPane* aPane);
    void RemovePlaylistEntry(TInt aIndex);
    void ClearPlaylistL();
    void AppendPlaylistL(TBool aFolder);
    void PlaylistFileL(TBool aSave);
    TBuf<64> iPlaylistSearch;
    void SelectTrack(TInt aIndex);
    void PlayPause();
    void StartTrack();
    void Navigate(TInt aDirection);
    void Stop();
    void SetVolume(TInt aDirection);
    void ToggleMute();
    void Refresh();
    void HandleForegroundEventL(TBool aForeground);
    void UpdateOverlayL();
    CMusicView* iView;
    CPlayerOverlay* iOverlay;
    TBool iAlwaysOnTop;
    TBool iMuted;
    TInt iPreMuteVolume;
    CPeriodic* iPoll;
    CArrayFixFlat<TFileName>* iQueue;
    TInt iQueueIndex;
    TBool iStacked;
    TBool iClosing;
    TBool iWorkerActive;
    TBool iNavigateOnStop;
    TBool iShuffle;
    TInt iClosePolls;
    TShuffleQueue iShuffleQueue;
    TInt iPlaylistRow, iPlaylistTop;
    TFileName iLastFolder;
    TFileName iPendingOpen;
    RThread iThread;
    TPlayback iState;
    PsgPreferences iPendingPsg;
    TFileName iTrack;
    TBuf<96> iStatus;
    };

// A separate Window Server session keeps overlay events out of Eikon's
// normal event stream. The group never accepts keyboard focus.
class CPlayerOverlay : public CActive
    {
public:
    CPlayerOverlay(CMusicUi& ui, const CMusicView& view)
        : CActive(EPriorityStandard), iUi(ui), iView(view), iGroup(0),
          iWindow(0), iScreen(0), iGc(0), iVisible(EFalse), iTap(EFalse) {}
    void ConstructL()
        {
        User::LeaveIfError(iWs.Connect());
        iGroup = new(ELeave) RWindowGroup(iWs);
        User::LeaveIfError(iGroup->Construct(1, EFalse));
        iGroup->EnableReceiptOfFocus(EFalse);
        iWindow = new(ELeave) RBackedUpWindow(iWs);
        iScreen = new(ELeave) CWsScreenDevice(iWs);
        User::LeaveIfError(iScreen->Construct());
        User::LeaveIfError(iScreen->CreateContext(iGc));
        User::LeaveIfError(iWindow->Construct(*iGroup, iScreen->DisplayMode(), 2));
        User::LeaveIfError(iWindow->SetExtentErr(iView.PositionRelativeToScreen(), iView.Size()));
        iWindow->MaintainBackup();
        iWindow->SetShadowHeight(2);
        iWindow->SetShadowDisabled(EFalse);
        iWindow->SetPointerGrab(ETrue);
        iWindow->SetVisible(EFalse);
        iWindow->Activate();
        CActiveScheduler::Add(this);
        Listen();
        }
    ~CPlayerOverlay()
        {
        Cancel();
        delete iGc;
        delete iScreen;
        if (iWindow) { iWindow->Close(); delete iWindow; }
        if (iGroup) { iGroup->Close(); delete iGroup; }
        iWs.Close();
        }
    void Show(TBool visible)
        {
        if (visible && !iVisible)
            {
            iWindow->SetPosition(iView.PositionRelativeToScreen());
            iGroup->SetOrdinalPosition(0, 1);
            }
        if (visible != iVisible)
            {
            iTap = EFalse;
            iVisible = visible;
            iWindow->SetVisible(visible);
            }
        if (visible)
            {
            iGc->Activate(*iWindow);
            iView.PaintOverlay(*iGc);
            iGc->Deactivate();
            }
        iWs.Flush();
        }
private:
    void Listen()
        {
        iWs.EventReady(&iStatus);
        SetActive();
        }
    void DoCancel() { iWs.EventReadyCancel(); }
    void RunL()
        {
        if (iStatus.Int() != KErrNone) return;
        TWsEvent event;
        iWs.GetEvent(event);
        if (iVisible && event.Type() == EEventPointer)
            {
            const TPointerEvent& pointer = *event.Pointer();
            if (pointer.iType == TPointerEvent::EButton1Down)
                iTap = ETrue;
            else if (pointer.iType == TPointerEvent::EButton1Up)
                {
                const TBool activate = iTap && TRect(TPoint(0,0), iView.Size()).Contains(pointer.iPosition);
                iTap = EFalse;
                if (activate) iUi.ActivateFloatingPlayer();
                }
            }
        Listen();
        }
    CMusicUi& iUi;
    const CMusicView& iView;
    RWsSession iWs;
    RWindowGroup* iGroup;
    RBackedUpWindow* iWindow;
    CWsScreenDevice* iScreen;
    CWindowGc* iGc;
    TBool iVisible, iTap;
    };

void CLevelMeter::ConstructL(const CCoeControl& parent)
    {
    SetContainerWindowL(parent);

    }

void CLevelMeter::SetLevels(TInt master, const TInt* channels, TInt count)
    {
    if (master < 0) master = 0;
    if (master > 100) master = 100;
    TBool changed = master != iMaster || count != iChannelCount;
    iMaster = master;
    iChannelCount = count;
    for (TInt i = 0; i < 4; ++i)
        {
        TInt level = channels[i];
        if (level < 0) level = 0;
        if (level > 15) level = 15;
        if (level != iChannel[i]) changed = ETrue;
        iChannel[i] = level;
        }
    if (changed)
        DrawDeferred();
    }

void CLevelMeter::Draw(const TRect&) const { Paint(SystemGc()); }

void CLevelMeter::Paint(CWindowGc& gc) const
    {
    const TPoint origin = Rect().iTl;
    gc.SetBrushStyle(CGraphicsContext::ESolidBrush);
    gc.SetPenStyle(CGraphicsContext::ENullPen);
    TRect master(0, 3, 65, 10);
    master.Move(origin);
    gc.SetBrushColor(TRgb(180, 208, 233));
    gc.DrawRect(master);
    if (iMaster > 0)
        {
        master.iBr.iX = master.iTl.iX + (65 * iMaster + 50) / 100;
        gc.SetBrushColor(TRgb(47, 126, 201));
        gc.DrawRect(master);
        }
    const TRgb colors[] = {TRgb(46, 112, 203), TRgb(26, 144, 84),
                           TRgb(204, 92, 31), TRgb(137, 65, 156)};
    for (TInt channel = 0; channel < 4; ++channel)
        {
        const TInt y = 1 + channel * 3;
        TRect bar(150, y, 194, y + 2);
        bar.Move(origin);
        gc.SetBrushColor(channel < iChannelCount ? TRgb(225, 232, 238) : TRgb(255, 255, 255));
        gc.DrawRect(bar);
        if (channel < iChannelCount && iChannel[channel] > 0)
            {
            bar.iBr.iX = bar.iTl.iX + 44 * iChannel[channel] / 15;
            gc.SetBrushColor(colors[channel]);
            gc.DrawRect(bar);
            }
        }
    gc.SetPenStyle(CGraphicsContext::ESolidPen);
    gc.SetBrushStyle(CGraphicsContext::ENullBrush);
    }

void CMusicView::ConstructL(const TRect& aRect)
    {
    CreateWindowL();
    Window().SetShadowHeight(2);
    Window().SetShadowDisabled(EFalse);
    Window().PointerFilter(EPointerFilterDrag, 0);
    SetRectL(aRect);
    TFontSpec font(_L("Arial"), 6 * 20); // Font height is in twips.
    iSmallFont = iCoeEnv->CreateScreenFontL(font);
    font.iFontStyle.SetStrokeWeight(EStrokeWeightBold);
    iCaptionFont = iCoeEnv->CreateScreenFontL(font);
    TFontSpec title(_L("Arial"), 8 * 20);
    title.iFontStyle.SetStrokeWeight(EStrokeWeightBold);
    iTitleFont = iCoeEnv->CreateScreenFontL(title);
    TRect fitted = aRect;
    fitted.iBr.iY = fitted.iTl.iY + GridY(aRect.Height());
    SetRectL(fitted);

    CFieldValue** values[] = {&iMixer, &iFilter, &iVolumeText, &iTime,
        &iTotal, &iTrack, &iFormat, &iStatus, &iShuffleText};
    for (TInt i = 0; i < 9; ++i)
        {
        *values[i] = new(ELeave) CFieldValue;
        (*values[i])->SetContainerWindowL(*this);
        (*values[i])->SetObserver(this);
        (*values[i])->SetNonFocusing();
        (*values[i])->SetFont(iSmallFont);
        }

    iMeter = new(ELeave) CLevelMeter;
    iMeter->ConstructL(*this);

    const TPtrC labels[] = {_L("Open"), _L("Pause"), _L("Stop"),
        _L("Prev"), _L("Next")};
    for (TInt i = 0; i < 5; ++i)
        {
        iButtons[i] = new(ELeave) CEikCommandButton;
        iButtons[i]->SetContainerWindowL(*this);
        iButtons[i]->SetObserver(this);
        iButtons[i]->SetNonFocusing();
        iButtons[i]->SetBehavior(EEikButtonStaysClear);
        iButtons[i]->SetTextL(labels[i]);
        iButtons[i]->Label()->SetFont(iSmallFont);
        }
    LayoutControls();
    for (TInt i = 0; i < 10; ++i)
        ComponentControl(i)->ActivateL();
    for (TInt i = 0; i < 5; ++i)
        iButtons[i]->ActivateL();
    ActivateL();
    }

CMusicView::~CMusicView()
    {
    for (TInt i = 0; i < 5; ++i)
        delete iButtons[i];
    delete iMeter;
    delete iMixer;
    delete iFilter;
    delete iShuffleText;
    delete iVolumeText;
    delete iTime;
    delete iTotal;
    delete iFormat;
    delete iStatus;
    delete iTrack;
    if (iTitleFont)
        iCoeEnv->ReleaseScreenFont(iTitleFont);
    if (iCaptionFont)
        iCoeEnv->ReleaseScreenFont(iCaptionFont);
    if (iSmallFont)
        iCoeEnv->ReleaseScreenFont(iSmallFont);
    }

TInt CMusicView::CountComponentControls() const
    {
    return 15;
    }

CCoeControl* CMusicView::ComponentControl(TInt index) const
    {
    if (index == 0) return iMixer;
    if (index == 1) return iFilter;
    if (index == 2) return iVolumeText;
    if (index == 3) return iTime;
    if (index == 4) return iTotal;
    if (index == 5) return iTrack;
    if (index == 6) return iFormat;
    if (index == 7) return iStatus;
    if (index == 8) return iMeter;
    if (index == 9) return iShuffleText;
    return iButtons[index - 10];
    }

TInt CMusicView::GridY(TInt y) const
    {
    const TInt extra = iCaptionFont && iCaptionFont->HeightInPixels() > 10 ?
        iCaptionFont->HeightInPixels() - 10 : 0;
    return y + (y < 15 ? extra * y / 15 : extra + extra * (y - 15) / 12);
    }

TRect CMusicView::GridRect(TInt left, TInt top, TInt right, TInt bottom) const
    {
    return TRect(left, GridY(top), right, GridY(bottom));
    }

TInt CMusicView::RowBaseline(TInt top) const
    {
    const TInt ascent = Max(iSmallFont->AscentInPixels(), iCaptionFont->AscentInPixels());
    const TInt descent = Max(iSmallFont->HeightInPixels() - iSmallFont->AscentInPixels(),
                             iCaptionFont->HeightInPixels() - iCaptionFont->AscentInPixels());
    return GridY(top) + ascent + Max(0, (GridY(top + 12) - GridY(top) - ascent - descent) / 2);
    }

TInt CMusicView::StatusLeft() const
    {
    return 157;
    }

TInt CMusicView::MixerColumn(TInt index) const
    {
    const TInt mixerValue = Max(52, 4 + iCaptionFont->TextWidthInPixels(_L("Mixer:")) + 3);
    const TInt filterLabel = mixerValue + iSmallFont->TextWidthInPixels(_L("A-Law")) + 8;
    const TInt filterValue = filterLabel + iCaptionFont->TextWidthInPixels(_L("Filter:")) + 3;
    const TInt shuffleLabel = filterValue + Max(iSmallFont->TextWidthInPixels(_L("On")),
        iSmallFont->TextWidthInPixels(_L("Off"))) + 8;
    const TInt shuffleValue = shuffleLabel + iCaptionFont->TextWidthInPixels(_L("Shuffle:")) + 3;
    const TInt columns[] = {mixerValue, filterLabel, filterValue, shuffleLabel, shuffleValue};
    return columns[index];
    }

void CMusicView::Draw(const TRect&) const { PaintPanel(SystemGc()); }

void CMusicView::PaintPanel(CWindowGc& gc) const
    {
    const TRect bounds(0, 0, Rect().Width(), Rect().Height());
    gc.SetPenStyle(CGraphicsContext::ENullPen);
    gc.SetBrushStyle(CGraphicsContext::ESolidBrush);
    gc.SetBrushColor(TRgb(255, 255, 255));
    gc.DrawRect(bounds);
    gc.SetBrushColor(TRgb(17, 43, 65));
    gc.DrawRect(GridRect(1, 1, 249, 15));
    gc.SetBrushColor(TRgb(220, 244, 215));
    gc.DrawRect(GridRect(52, 51, 151, 63));
    gc.DrawRect(GridRect(201, 51, 249, 63));
    gc.SetBrushColor(TRgb(187, 220, 247));
    gc.DrawRect(GridRect(StatusLeft(), 2, 231, 13));
    const TRect close = GridRect(234, 2, 248, 13);
    gc.SetBrushColor(iClosePressed ? TRgb(176, 0, 0) : TRgb(255, 0, 0));
    gc.DrawRect(close);
    gc.SetPenStyle(CGraphicsContext::ESolidPen);
    gc.SetBrushStyle(CGraphicsContext::ENullBrush);
    const TPoint topRight(close.iBr.iX - 1, close.iTl.iY);
    const TPoint bottomLeft(close.iTl.iX, close.iBr.iY - 1);
    const TPoint bottomRight(close.iBr.iX - 1, close.iBr.iY - 1);
    const TRgb light(255, 156, 156);
    const TRgb shadow(128, 0, 0);
    gc.SetPenColor(iClosePressed ? shadow : light);
    gc.DrawLine(bottomLeft, close.iTl);
    gc.DrawLine(close.iTl, topRight);
    gc.SetPenColor(iClosePressed ? light : shadow);
    gc.DrawLine(topRight, bottomRight);
    gc.DrawLine(bottomRight, bottomLeft);
    gc.SetPenColor(TRgb(205, 205, 205));
    for (TInt y = 15; y <= 63; y += 12)
        gc.DrawLine(TPoint(1, GridY(y)), TPoint(249, GridY(y)));
    gc.UseFont(iTitleFont);
    gc.SetPenColor(TRgb(255, 255, 255));
    gc.DrawText(_L("PatiSonic"), TPoint(4, GridY(1) + 1 + iTitleFont->AscentInPixels() +
        Max(0, (12 - iTitleFont->HeightInPixels()) / 2)));
    gc.DiscardFont();
    gc.UseFont(iCaptionFont);
    gc.SetPenColor(TRgb(0, 0, 0));
    gc.DrawText(_L("Mixer:"), TPoint(4, RowBaseline(15)));
    gc.DrawText(_L("Filter:"), TPoint(MixerColumn(1), RowBaseline(15)));
    gc.DrawText(_L("Shuffle:"), TPoint(MixerColumn(3), RowBaseline(15)));
    gc.DrawText(_L("Volume:"), TPoint(4, RowBaseline(27)));
    gc.DrawText(_L("Chan:"), TPoint(156, RowBaseline(27)));
    gc.DrawText(_L("Time:"), TPoint(4, RowBaseline(39)));
    gc.DrawText(_L("Total:"), TPoint(106, RowBaseline(39)));
    gc.DrawText(_L("Track:"), TPoint(4, RowBaseline(51)));
    gc.DrawText(_L("Format:"), TPoint(156, RowBaseline(51)));
    gc.DiscardFont();
    gc.DrawRect(bounds);
    }

void CMusicView::PaintOverlay(CWindowGc& gc) const
    {
    PaintPanel(gc);
    const CFieldValue* fields[] = {iMixer, iFilter, iShuffleText, iVolumeText,
        iTime, iTotal, iTrack, iFormat, iStatus};
    for (TInt i = 0; i < 9; ++i) fields[i]->Paint(gc);
    iMeter->Paint(gc);
    const TPtrC labels[] = {_L("Open"), iLastPlaying == 1 ? _L("Pause") :
        (iLastPlaying == 2 ? _L("Resume") : _L("Play")), _L("Stop"), _L("Prev"), _L("Next")};
    gc.UseFont(iSmallFont);
    gc.SetPenColor(TRgb(0,0,0));
    gc.SetBrushStyle(CGraphicsContext::ESolidBrush);
    gc.SetBrushColor(TRgb(200,204,230));
    for (TInt i = 0; i < 5; ++i)
        {
        const TRect box = iButtons[i]->Rect();
        gc.DrawRect(box);
        gc.DrawText(labels[i], box, iSmallFont->AscentInPixels() +
            Max(0, (box.Height() - iSmallFont->HeightInPixels()) / 2),
            CGraphicsContext::ECenter);
        }
    gc.SetBrushStyle(CGraphicsContext::ENullBrush);
    gc.DiscardFont();
    }

void CMusicView::HandlePointerEventL(const TPointerEvent& event)
    {
    const TBool inClose = GridRect(233, 0, 250, 15).Contains(event.iPosition);
    if (event.iType == TPointerEvent::EButton1Down && inClose)
        {
        iClosePressed = ETrue;
        SetPointerCapture();
        DrawDeferred();
        return;
        }
    if (iClosePressed)
        {
        if (event.iType == TPointerEvent::EButton1Up)
            {
            iClosePressed = EFalse;
            SetPointerCapture(EFalse);
            DrawDeferred();
            if (inClose)
                iUi.HandleCommandL(EEikCmdExit);
            }
        return;
        }
    if (event.iType == TPointerEvent::EButton1Down &&
        event.iPosition.iY >= 0 && event.iPosition.iY < GridY(15) &&
        event.iPosition.iX < Rect().Width() - 17)
        {
        iDragging = ETrue;
        iDragGrabOffset = event.iPosition;
        SetPointerCapture();
        return;
        }
    if (!iDragging)
        {
        CCoeControl::HandlePointerEventL(event);
        return;
        }
    if (event.iType == TPointerEvent::EDrag)
        {
        // The pointer is reported in window coordinates. Move the window
        // without resetting its extent or laying out its children again.
        const TPoint target = Position() + event.iPosition - iDragGrabOffset;
        if (target != Position())
            SetPosition(target);
        return;
        }
    if (event.iType == TPointerEvent::EButton1Up)
        {
        iDragging = EFalse;
        SetPointerCapture(EFalse);
        }
    }

void CMusicView::LayoutControls()
    {
    if (!iButtons[4])
        return;
    TRAPD(error,
        {
        const TRgb white(255,255,255);
        const TRgb green(220,244,215);
        const TInt statusBaseline = GridY(2) + iSmallFont->AscentInPixels() +
            Max(0, (GridY(13) - GridY(2) - iSmallFont->HeightInPixels()) / 2);
        iStatus->SetFieldL(GridRect(StatusLeft(), 2, 231, 13), statusBaseline, TRgb(187,220,247));
        iMixer->SetFieldL(GridRect(MixerColumn(0), 16, MixerColumn(1) - 3, 27), RowBaseline(15), white);
        iFilter->SetFieldL(GridRect(MixerColumn(2), 16, MixerColumn(3) - 3, 27), RowBaseline(15), white);
        iShuffleText->SetFieldL(GridRect(MixerColumn(4), 16, 249, 27), RowBaseline(15), white);
        iVolumeText->SetFieldL(GridRect(119, 28, 153, 39), RowBaseline(27), white, CGraphicsContext::ERight);
        iMeter->SetRectL(GridRect(52, 27, 249, 39));
        iTime->SetFieldL(GridRect(52, 40, 100, 51), RowBaseline(39), white, CGraphicsContext::ERight);
        iTotal->SetFieldL(GridRect(151, 40, 196, 51), RowBaseline(39), white, CGraphicsContext::ERight);
        iTrack->SetFieldL(GridRect(52, 52, 151, 63), RowBaseline(51), green);
        iFormat->SetFieldL(GridRect(201, 52, 249, 63), RowBaseline(51), green);
        for (TInt i = 0; i < 5; ++i)
            {
            iButtons[i]->SetRectL(GridRect(1 + i * 50, 64, 49 + i * 50, 82));
            CEikLabel* label = iButtons[i]->Label();
            TRect labelRect = iButtons[i]->Rect();
            labelRect.Shrink(2, 1);
            label->SetRectL(labelRect);
            }
        });
    (void)error;
    }

void CMusicView::SizeChanged()
    {
    LayoutControls();
    }

void CMusicView::RefreshL()
    {
    TBuf<32> mixer(_L("A-Law"));
    if (iLastMixer.Compare(mixer) != 0)
        {
        iMixer->SetTextL(mixer);
        iMixer->DrawDeferred();
        iLastMixer.Copy(mixer);
        }
    TBuf<16> filter(iUi.Filtered() ? _L("On") : _L("Off"));
    if (iLastFilter.Compare(filter) != 0)
        {
        iFilter->SetTextL(filter);
        iFilter->DrawDeferred();
        iLastFilter.Copy(filter);
        }
    const TPtrC shuffle(iUi.Shuffle() ? _L("On") : _L("Off"));
    if (iLastShuffle.Compare(shuffle) != 0)
        {
        iShuffleText->SetTextL(shuffle);
        iShuffleText->DrawDeferred();
        iLastShuffle.Copy(shuffle);
        }
    TBuf<8> volume;
    volume.Format(_L("%d%%"), iUi.Volume());
    if (iLastVolume != iUi.Volume())
        {
        iVolumeText->SetTextL(volume);
        iVolumeText->DrawDeferred();
        iLastVolume = iUi.Volume();
        }
    TBuf<16> elapsed;
    if (iUi.Track().Length())
        FormatClock(iUi.Elapsed(), elapsed);
    else
        elapsed.Copy(_L("--:--"));
    if (iLastTime.Compare(elapsed) != 0)
        {
        iTime->SetTextL(elapsed);
        iTime->DrawDeferred();
        iLastTime.Copy(elapsed);
        }
    TBuf<16> total;
    if (iUi.Total() < 0)
        total.Copy(_L("--:--"));
    else
        FormatClock(iUi.Total(), total);
    if (iLastTotal.Compare(total) != 0)
        {
        iTotal->SetTextL(total);
        iTotal->DrawDeferred();
        iLastTotal.Copy(total);
        }
    TFileName track;
    if (iUi.Track().Length())
        {
        TrackLabel(iUi.Track(), track);
        }
    else
        track.Copy(_L("No track selected"));
    if (iSmallFont->TextWidthInPixels(track) > 95)
        {
        while (track.Length() && iSmallFont->TextWidthInPixels(track) > 84)
            track.SetLength(track.Length() - 1);
        track.Append(_L("..."));
        }
    if (iLastTrack.Compare(track) != 0)
        {
        iTrack->SetTextL(track);
        iTrack->DrawDeferred();
        iLastTrack.Copy(track);
        }
    if (iLastStatus.Compare(iUi.Status()) != 0)
        {
        const TInt statusLength = iUi.Status().Length() < 48 ?
            iUi.Status().Length() : 48;
        TBuf<48> status;
        status.Copy(iUi.Status().Left(statusLength));
        if (iSmallFont->TextWidthInPixels(status) > 71)
            {
            const TInt available = 71 - iSmallFont->TextWidthInPixels(_L("..."));
            while (status.Length() && iSmallFont->TextWidthInPixels(status) > available)
                status.SetLength(status.Length() - 1);
            status.Append(_L("..."));
            }
        iStatus->SetTextL(status);
        iStatus->DrawDeferred();
        iLastStatus.Copy(iUi.Status());
        }
    TBuf<12> format;
    switch (iUi.Format())
        {
        case EVtx: format.Copy(_L("VTX")); break;
        case EYm: format.Copy(_L("YM")); break;
        case EPt3: format.Copy(_L("PT3")); break;
        case EStc: format.Copy(_L("STC")); break;
        case EAy: format.Copy(_L("AY")); break;
        case ESqt: format.Copy(_L("SQT")); break;
        case EMod: format.Copy(_L("MOD")); break;
        default: format.Copy(_L("--")); break;
        }
    if (iLastFormat.Compare(format) != 0)
        {
        iFormat->SetTextL(format);
        iFormat->DrawDeferred();
        iLastFormat.Copy(format);
        }
    const TInt playing = iUi.Active() ? (iUi.WantsPause() ? 2 : 1) : 0;
    if (playing != iLastPlaying)
        {
        iButtons[1]->SetTextL(playing == 2 ? _L("Resume") :
            (playing == 1 ? _L("Pause") : _L("Play")));
        iButtons[1]->DrawDeferred();
        iLastPlaying = playing;
        }
    TInt channels[4];
    for (TInt i = 0; i < 4; ++i)
        channels[i] = iUi.Active() && !iUi.WantsPause() ? iUi.ChannelLevel(i) : 0;
    iMeter->SetLevels(iUi.Volume(), channels, iUi.ChannelCount());
    }

void CMusicView::HandleControlEventL(CCoeControl* control, TCoeEvent event)
    {
    if (event != EEventStateChanged)
        return;
    const TInt commands[] = {EPlayerOpen, EPlayerPlay, EPlayerStop,
        EPlayerPrevious, EPlayerNext};
    for (TInt i = 0; i < 5; ++i)
        if (control == iButtons[i])
            {
            iUi.HandleCommandL(commands[i]);
            return;
            }
    }

TKeyResponse CMusicView::OfferKeyEventL(const TKeyEvent& key, TEventCode type)
    {
    if (type != EEventKey)
        return EKeyWasNotConsumed;
    if (key.iModifiers & EModifierCtrl)
        {
        if (key.iModifiers & EModifierShift)
            {
            if (key.iCode != 20 && key.iCode != 't' && key.iCode != 'T')
                return EKeyWasNotConsumed;
            iUi.HandleCommandL(EPlayerAlwaysOnTop);
            return EKeyWasConsumed;
            }
        switch (key.iCode)
            {
            case 5: case 'e': case 'E': iUi.HandleCommandL(EEikCmdExit); break;
            case 15: case 'o': case 'O': iUi.HandleCommandL(EPlayerOpen); break;
            case 12: case 'l': case 'L': iUi.HandleCommandL(EPlayerPlaylist); break;
            case 6: case 'f': case 'F': iUi.HandleCommandL(EPlayerSearchPlaylist); break;
            case 21: case 'u': case 'U': iUi.HandleCommandL(EPlayerMute); break;
            default: return EKeyWasNotConsumed;
            }
        return EKeyWasConsumed;
        }
    switch (key.iCode)
        {
        case EKeyUpArrow: iUi.HandleCommandL(EPlayerVolumeUp); break;
        case EKeyDownArrow: iUi.HandleCommandL(EPlayerVolumeDown); break;
        case EKeyLeftArrow: iUi.HandleCommandL(EPlayerPrevious); break;
        case EKeyRightArrow: iUi.HandleCommandL(EPlayerNext); break;
        case EKeyEnter: case ' ': iUi.HandleCommandL(EPlayerPlay); break;
        case EKeyEscape: iUi.HandleCommandL(EPlayerStop); break;
        case 'o': case 'O': iUi.HandleCommandL(EPlayerOpen); break;
        case 'l': case 'L': iUi.HandleCommandL(EPlayerPlaylist); break;
        case 'n': case 'N': iUi.HandleCommandL(EPlayerNext); break;
        case 'p': case 'P': iUi.HandleCommandL(EPlayerPrevious); break;
        case 'm': case 'M': iUi.HandleCommandL(EPlayerMute); break;
        default: return EKeyWasNotConsumed;
        }
    return EKeyWasConsumed;
    }

void CMusicUi::Refresh()
    {
    if (iView)
        {
        TRAPD(error, iView->RefreshL());
        TRAPD(overlayError, UpdateOverlayL());
        (void)overlayError;
        (void)error;
        }
    }

void CMusicUi::UpdateOverlayL()
    {
    const TBool visible = iAlwaysOnTop && !iClosing &&
        iEikonEnv->WsSession().GetFocusWindowGroup() != iEikonEnv->RootWin().Identifier();
    if (visible && !iOverlay)
        {
        CPlayerOverlay* overlay = new(ELeave) CPlayerOverlay(*this, *iView);
        CleanupStack::PushL(overlay);
        overlay->ConstructL();
        CleanupStack::Pop();
        iOverlay = overlay;
        }
    if (iOverlay) iOverlay->Show(visible);
    }

void CMusicUi::HandleForegroundEventL(TBool)
    {
    if (iStacked) UpdateOverlayL();
    }

void CMusicUi::ActivateFloatingPlayer()
    {
    iEikonEnv->RootWin().SetOrdinalPosition(0);
    iEikonEnv->WsSession().Flush();
    }

void CMusicUi::ConstructL()
    {
    BaseConstructL();
    iPoll = CPeriodic::NewL(CActive::EPriorityLow);
    iView = new(ELeave) CMusicView(*this);
    const TRect client = ClientRect();
    TInt width = 250;
    TInt height = 83;
    if (client.Width() < width + 16)
        width = client.Width() - 16;
    if (client.Height() < height + 16)
        height = client.Height() - 16;
    const TPoint topLeft(client.iTl.iX + 8, client.iTl.iY + 8);
    iView->ConstructL(TRect(topLeft, TSize(width, height)));
    AddToStackL(iView);
    iStacked = ETrue;
    iStatus.Copy(_L("Ready"));
    iShuffleQueue.Seed(User::TickCount());
    TRAPD(settingsError, LoadSettings());
    (void)settingsError;
    Refresh();
    }

CMusicUi::~CMusicUi()
    {
    delete iOverlay;
    if (iPoll)
        iPoll->Cancel();
    if (Active())
        {
        TRequestStatus finished;
        iThread.Logon(finished);
        iState.iAction = EStopAudio;
        User::WaitForRequest(finished);
        iThread.Close();
        }
    if (iStacked)
        RemoveFromStack(iView);
    delete iView;
    delete iPoll;
    delete iQueue;
    }

TBool CMusicUi::ProcessCommandParametersL(TApaCommand command, TFileName& path,
                                          const TDesC8&)
    {
    if (command == EApaCommandOpen && TrackFormat(path) != EUnsupported)
        OpenFileL(path);
    // Tracker files are raw input, so Eikon must not open them as document stores.
    path.Zero();
    return EFalse;
    }

void CMusicUi::OpenFileL(const TDesC& path)
    {
    if (iClosing || TrackFormat(path) == EUnsupported || path.Length() > iPendingOpen.MaxLength())
        return;
    if (Active())
        {
        iPendingOpen.Copy(path);
        iNavigateOnStop = EFalse;
        Stop();
        }
    else
        {
        if (LoadTrackL(path)) StartTrack();
        Refresh();
        }
    }

void CMusicUi::OpenL()
    {
    if (Active())
        {
        iStatus.Copy(_L("Stop the current track before opening another."));
        return;
        }
    TFileName path(iTrack);
    if (!path.Length())
        path.Copy(iLastFolder.Length() ? TPtrC(iLastFolder) : TPtrC(_L("C:\\")));
    CEikFileOpenDialog* dialog = new(ELeave) CEikFileOpenDialog(&path);
    if (!dialog->ExecuteLD(R_EIK_DIALOG_FILE_OPEN))
        return;
    LoadTrackL(path);
    }

// Song table of an .ay file: the header holds the song count minus one at offset 16 and the first song at 17.
// Anything unreadable or not ZXAYEMUL counts as a single-song entry.
static void AySongTable(RFs& fs, const TDesC& file, TInt& count, TInt& first)
    {
    count = 1;
    first = 0;
    RFile f;
    if (f.Open(fs, file, EFileRead | EFileShareReadersOnly) != KErrNone)
        return;
    TBuf8<20> head;
    if (f.Read(head) == KErrNone && head.Length() == 20 && head.Left(8).Compare(_L8("ZXAYEMUL")) == 0)
        {
        count = head[16] + 1;
        first = head[17] < count ? head[17] : 0;
        }
    f.Close();
    }

// Appends the playlist entries of one file: one per song for a multi-song .ay, else the file itself. Returns the
// index (within the appended group) of the file's first song, and the group size in aCount.
static TInt AppendTrackEntriesL(RFs& fs, CArrayFixFlat<TFileName>& queue, const TFileName& file,
                                TInt aLimit, TInt& aCount, TBool aForce = EFalse)
    {
    TInt count = 1, first = 0;
    if (TrackFormat(file) == EAy && file.Length() + KAySongSuffixMax <= file.MaxLength())
        AySongTable(fs, file, count, first);
    if (aForce)
        while (queue.Count() && queue.Count() + count > aLimit)
            queue.Delete(queue.Count() - 1);
    // aCount is what was actually appended.
    aCount = Min(count, aLimit - queue.Count());
    if (aCount <= 0)
        {
        aCount = 0;
        return 0;
        }
    if (count == 1)
        {
        queue.AppendL(file);
        return 0;
        }
    for (TInt i = 0; i < count && queue.Count() < aLimit; ++i)
        {
        TFileName entry(file);
        entry.Append('?');
        entry.AppendNum(i + 1);
        queue.AppendL(entry);
        }
    return first;
    }

TBool CMusicUi::LoadTrackL(const TDesC& aEntry)
    {
    const TPtrC path = TrackFile(aEntry);
    const TInt wanted = TrackSong(aEntry);
    if (TrackFormat(path) == EUnsupported)
        {
        iStatus.Copy(_L("Choose a VTX, PT3, YM, MOD, SQT, STC or AY file."));
        return EFalse;
        }
    TParsePtrC parsed(path);
    TFileName pattern(parsed.DriveAndPath());
    if (pattern.Length() == pattern.MaxLength())
        {
        iStatus.Copy(_L("Folder path is too long."));
        return EFalse;
        }
    iLastFolder = pattern;
    pattern.Append('*');
    RFs fs;
    User::LeaveIfError(fs.Connect());
    CDir* entries = 0;
    const TInt listError = fs.GetDir(pattern, KEntryAttNormal, ESortByName, entries);
    fs.Close();
    if (listError != KErrNone)
        {
        delete entries;
        iStatus.Copy(_L("Could not read the music folder."));
        return EFalse;
        }
    CleanupStack::PushL(entries);
    CArrayFixFlat<TFileName>* queue = new(ELeave) CArrayFixFlat<TFileName>(16);
    CleanupStack::PushL(queue);
    TInt selected = KErrNotFound;
    RFs& listFs = iEikonEnv->FsSession();
    for (TInt i = 0; i < entries->Count(); ++i)
        {
        if (TrackFormat((*entries)[i].iName) == EUnsupported)
            continue;
        TFileName item(parsed.DriveAndPath());
        if ((*entries)[i].iName.Length() > item.MaxLength() - item.Length())
            continue;
        item.Append((*entries)[i].iName);
        const TBool match = item.CompareF(path) == 0;
        TInt group = 0;
        // The requested file always gets all its songs in, evicting trailing entries if the queue is full.
        const TInt first = AppendTrackEntriesL(listFs, *queue, item, TShuffleQueue::KTrackLimit, group, match);
        const TInt before = queue->Count() - group;
        if (match && group > 0)
            {
            const TInt pick = wanted > 0 && wanted <= group ? wanted - 1 : first;
            selected = before + Min(pick, group - 1);
            }
        }
    CleanupStack::Pop();
    CleanupStack::PopAndDestroy();
    if (selected == KErrNotFound)
        {
        delete queue;
        iStatus.Copy(_L("No supported music files in this folder."));
        return EFalse;
        }
    delete iQueue;
    iQueue = queue;
    ResetPlaylistPosition();
    iQueueIndex = selected;
    iTrack = queue->At(selected);
    iState.iElapsedSeconds = 0;
    iState.iTotalSeconds = -1;
    iStatus.Copy(_L("Ready"));
    return ETrue;
    }

_LIT(KSettingsPath, "C:\\System\\Data\\PatiSonic.ini");

struct TPlayerSettings
    {
    TInt iVersion, iVolume, iFiltered, iShuffle, iLength;
    TText iPath[256];
    };

void CMusicUi::LoadSettings()
    {
    RFs& fs = iEikonEnv->FsSession();
    RFile file;
    if (file.Open(fs, KSettingsPath, EFileRead) != KErrNone) return;
    TPckgBuf<TPlayerSettings> data;
    const TInt error = file.Read(data);
    CleanupClosePushL(file);
    if (error != KErrNone || data.Length() != sizeof(TPlayerSettings))
        {
        CleanupStack::PopAndDestroy();
        return;
        }
    const TPlayerSettings& settings = data();
    if (settings.iVersion < 1 || settings.iVersion > 6 ||
        settings.iLength < 0 || settings.iLength > 256)
        {
        CleanupStack::PopAndDestroy();
        return;
        }
    if (settings.iVersion >= 5)
        {
        TPckgBuf<MixerLevels> mix;
        if (file.Read(mix) != KErrNone || mix.Length() != sizeof(MixerLevels))
            {
            CleanupStack::PopAndDestroy();
            return;
            }
        iState.SetMix(restoreMixerLevels(mix()));
        }
    if (settings.iVersion >= 6)
        {
        TPckgBuf<SavedPsgPreferences> psg;
        if (file.Read(psg) != KErrNone || psg.Length() != sizeof(SavedPsgPreferences))
            {
            CleanupStack::PopAndDestroy();
            return;
            }
        iPendingPsg = restorePsgPreferences(psg());
        }
    if (settings.iVersion == 1)
        {
        const TInt legacyPercent[] = {0, 6, 9, 14, 21, 32, 47, 63, 81, 100};
        if (settings.iVolume >= 0 && settings.iVolume <= 9)
            iState.iVolume = legacyPercent[settings.iVolume];
        }
    else if (settings.iVolume >= 0 && settings.iVolume <= 100)
        iState.iVolume = settings.iVolume;
    iState.iFiltered = settings.iFiltered != 0;
    iShuffle = (settings.iShuffle & 1) != 0;
    iAlwaysOnTop = settings.iVersion >= 4 && (settings.iShuffle & 2);
    if (settings.iLength)
        {
        const TPtrC path(settings.iPath, settings.iLength);
        const TPtrC file = TrackFile(path);
        TParsePtrC parsed(file);
        iLastFolder = parsed.DriveAndPath();
        }
    if (settings.iVersion >= 3)
        {
        TRAPD(queueError, RestorePlaylistL(file));
        if (queueError == KErrNone)
            {
            CleanupStack::PopAndDestroy();
            return;
            }
        }
    CleanupStack::PopAndDestroy();
    if (settings.iLength)
        {
        const TPtrC path(settings.iPath, settings.iLength);
        TEntry entry;
        if (fs.Entry(TrackFile(path), entry) == KErrNone && !entry.IsDir())
            {
            TRAPD(loadError, LoadTrackL(path));
            (void)loadError;
            }
        iStatus.Copy(_L("Ready"));
        }
    }

void CMusicUi::SaveSettings()
    {
    TPckgBuf<TPlayerSettings> data;
    TPlayerSettings& settings = data();
    Mem::FillZ(&settings, sizeof(settings));
    settings.iVersion = 6;
    settings.iVolume = iMuted ? iPreMuteVolume : iState.iVolume;
    settings.iFiltered = iState.iFiltered;
    settings.iShuffle = (iShuffle ? 1 : 0) | (iAlwaysOnTop ? 2 : 0);
    const TFileName& path = iTrack.Length() ? iTrack : iLastFolder;
    settings.iLength = path.Length();
    Mem::Copy(settings.iPath, path.Ptr(), path.Size());
    RFs& fs = iEikonEnv->FsSession();
    fs.MkDirAll(KSettingsPath);
    _LIT(KTempSettings, "C:\\System\\Data\\PatiSonic.tmp");
    RFile file;
    if (file.Replace(fs, KTempSettings, EFileWrite) != KErrNone) return;
    TPckgBuf<MixerLevels> mix;
    mix() = iState.Mix();
    TInt error = file.Write(data);
    if (error == KErrNone) error = file.Write(mix);
    TPckgBuf<SavedPsgPreferences> psg;
    psg().requested = iPendingPsg.requested;
    psg().fallback = iPendingPsg.fallback;
    psg().clock = iPendingPsg.clock;
    if (error == KErrNone) error = file.Write(psg);
    if (error == KErrNone) error = SavePlaylist(file);
    if (error == KErrNone) error = file.Flush();
    file.Close();
    if (error == KErrNone) fs.Replace(KTempSettings, KSettingsPath);
    }

void CMusicUi::ResetPlaylistPosition()
    {
    iShuffleQueue.Reset();
    iPlaylistRow = iPlaylistTop = -1;
    iPlaylistSearch.Zero();
    }

struct TPlaylistSession
    {
    TInt iCount, iSelected, iRow, iTop, iSearchLength;
    TText iSearch[64];
    };

void CMusicUi::RestorePlaylistL(RFile& file)
    {
    TPckgBuf<TPlaylistSession> header;
    User::LeaveIfError(file.Read(header));
    if (header.Length() != sizeof(TPlaylistSession)) User::Leave(KErrCorrupt);
    const TPlaylistSession& saved = header();
    if (saved.iCount < 0 || saved.iCount > TShuffleQueue::KTrackLimit ||
        saved.iSelected < 0 || saved.iSelected >= Max(1, saved.iCount) ||
        saved.iSearchLength < 0 || saved.iSearchLength > 64)
        User::Leave(KErrCorrupt);

    CArrayFixFlat<TFileName>* queue = new(ELeave) CArrayFixFlat<TFileName>(16);
    CleanupStack::PushL(queue);
    for (TInt i = 0; i < saved.iCount; ++i)
        {
        TPckgBuf<TUint16> length;
        User::LeaveIfError(file.Read(length));
        TFileName path;
        if (length.Length() != sizeof(TUint16) || !length() || length() > path.MaxLength())
            User::Leave(KErrCorrupt);
        path.SetLength(length());
        const TInt bytes = path.Size();
        TPtr8 raw(reinterpret_cast<TUint8*>(&path[0]), 0, bytes);
        User::LeaveIfError(file.Read(raw));
        if (raw.Length() != bytes || TrackFormat(path) == EUnsupported)
            User::Leave(KErrCorrupt);
        queue->AppendL(path);
        }
    CleanupStack::Pop();
    delete iQueue;
    iQueue = queue;
    ResetPlaylistPosition();
    iQueueIndex = saved.iSelected;
    iTrack.Zero();
    if (queue->Count()) iTrack.Copy(queue->At(iQueueIndex));
    iPlaylistSearch.Copy(TPtrC(saved.iSearch, saved.iSearchLength));
    iPlaylistRow = Max(-1, Min(saved.iRow, saved.iCount - 1));
    iPlaylistTop = Max(-1, Min(saved.iTop, saved.iCount - 1));
    }

TInt CMusicUi::SavePlaylist(RFile& file) const
    {
    TPckgBuf<TPlaylistSession> header;
    TPlaylistSession& state = header();
    Mem::FillZ(&state, sizeof(state));
    state.iCount = iQueue ? Min(iQueue->Count(), TInt(TShuffleQueue::KTrackLimit)) : 0;
    state.iSelected = state.iCount ? Min(iQueueIndex, state.iCount - 1) : 0;
    state.iRow = iPlaylistRow;
    state.iTop = iPlaylistTop;
    state.iSearchLength = iPlaylistSearch.Length();
    Mem::Copy(state.iSearch, iPlaylistSearch.Ptr(), iPlaylistSearch.Size());
    TInt error = file.Write(header);
    for (TInt i = 0; i < state.iCount && error == KErrNone; ++i)
        {
        const TFileName& path = iQueue->At(i);
        const TPckgBuf<TUint16> length(path.Length());
        error = file.Write(length);
        if (error == KErrNone)
            error = file.Write(TPtrC8(reinterpret_cast<const TUint8*>(path.Ptr()), path.Size()));
        }
    return error;
    }

void CMusicUi::PlayPause()
    {
    if (Active())
        {
        if (iState.iAction != EStopAudio)
            iState.iAction = WantsPause() ? EPlayAudio : EPauseAudio;
        return;
        }
    if (!iTrack.Length())
        {
        iStatus.Copy(_L("Open a track first."));
        return;
        }
    StartTrack();
    }

void CMusicUi::StartTrack()
    {
    for (TInt i = 0; i < 4; ++i)
        iState.iChannelLevel[i] = 0;
    iState.iElapsedSeconds = 0;
    iState.iTotalSeconds = -1;
    iState.iPath = iTrack;
    iState.iPsgPreferences = iPendingPsg;
    iState.iActivePsg = 0;
    iState.iCompleted = EFalse;
    iState.iAction = EPlayAudio;
    iState.iPaused = EFalse;
    // Allow room for the format's largest supported file, decoded data if
    // needed, and playback overhead. These limits are heap ceilings.
    const TTrackFormat format = Format();
    const TInt overhead = 64 * 1024;
    const TInt inputLimit = format == EMod ? 512 * 1024 : MaxVtxFile;
    const TInt decodeLimit = (format == EVtx || format == EYm) ?
        MaxVtxRegisters : (format == EAy ? KAyPlayerHeap : 0);
    const TInt error = iThread.Create(_L("PatiSonicAudio"), PlaybackThread,
                                     32768, 16384, inputLimit + decodeLimit + overhead, &iState);
    if (error != KErrNone)
        {
        iStatus.Format(_L("Could not start playback (%d)"), error);
        return;
        }
    iWorkerActive = ETrue;
    iStatus.Copy(_L("Playing"));
    // Keep audio scheduling at normal foreground priority even when
    // Eikon lowers the application's relative priority in the background.
    iThread.SetPriority(EPriorityAbsoluteForeground);
    iThread.Resume();
    iPoll->Start(100000, 100000, TCallBack(PollThread, this));
    }

static TInt PlaylistControlLetter(const TKeyEvent& key)
    {
    if (!(key.iModifiers & EModifierCtrl)) return 0;
    if (key.iCode >= 1 && key.iCode <= 26) return 'A' + key.iCode - 1;
    if (key.iCode >= 'a' && key.iCode <= 'z') return 'A' + key.iCode - 'a';
    return key.iCode;
    }

static void SetPlaylistKeyHintL(CEikButtonPanel& panel, TInt id, const TDesC& text)
    {
    CEikLabeledButton* button = panel.LabeledButtonById(id);
    if (button && button->Label())
        button->Label()->SetTextL(text);
    }

class CPlaylistDialog : public CEikDialog, public MEikListBoxObserver,
                        public MDesCArray
    {
public:
    CPlaylistDialog(const CArrayFixFlat<TFileName>& queue,
                    const CArrayFixFlat<TInt>& rows, TInt& selection, TInt& action,
                    TInt& visibleRow, TInt& topRow, TInt playing, const TDesC& search)
        : iQueue(queue), iRows(rows), iSelection(selection), iAction(action),
          iVisibleRow(visibleRow), iTopRow(topRow), iPlaying(playing), iSearch(search) {}
private:
    TInt MdcaCount() const { return iRows.Count(); }
    TPtrC MdcaPoint(TInt index) const
        {
        const TInt item = iRows.At(index);
        TFileName name;
        TrackLabel(iQueue.At(item), name);
        iRowText.Copy(item == iPlaying ? _L("> ") : _L("  "));
        iRowText.Append(name.Left(Min(name.Length(), iRowText.MaxLength() - iRowText.Length())));
        return iRowText;
        }
    CEikTextListBox* List()
        { return static_cast<CEikTextListBox*>(Control(KPlaylistList)); }
    void PreLayoutDynInitL()
        {
        CEikButtonPanel& panel = *ButtonPanel();
        SetPlaylistKeyHintL(panel, KPlaylistAddFolder, _L("Ctrl+Shift+I"));
        SetPlaylistKeyHintL(panel, KPlaylistAddFile, _L("Ctrl+I"));
        SetPlaylistKeyHintL(panel, KPlaylistSearch, _L("Ctrl+F"));
        SetPlaylistKeyHintL(panel, KPlaylistDelete, _L("Delete"));
        SetPlaylistKeyHintL(panel, KPlaylistClear, _L("Ctrl+X"));
        SetPlaylistKeyHintL(panel, EEikBidOk, _L("Enter"));
        SetPlaylistKeyHintL(panel, EEikBidCancel, _L("Esc"));
        panel.ResetMinimumSize();
        CEikLabel* summary = static_cast<CEikLabel*>(Control(KPlaylistSummary));
        TBuf<64> caption;
        if (iSearch.Length())
            {
            const TPtrC query = iSearch.Left(Min(iSearch.Length(), 20));
            const TPtrC suffix(iSearch.Length() > query.Length() ? _L("...") : _L(""));
            caption.Format(_L("%S%S   %d / %d"), &query, &suffix, MdcaCount(), iQueue.Count());
            }
        else
            caption.Format(_L("%d tracks"), iQueue.Count());
        summary->SetTextL(caption);
        CEikTextListBox* list = List();
        list->Model()->SetItemTextArray(this);
        list->Model()->SetOwnershipType(ELbmDoesNotOwnItemArray);
        list->CreateScrollBarFrameL()->SetScrollBarVisibilityL(
            CEikScrollBarFrame::EOff, CEikScrollBarFrame::EAuto);
        if (MdcaCount())
            {
            list->HandleItemAdditionL();
            TInt row = 0;
            while (row + 1 < MdcaCount() && iRows.At(row) != iSelection) ++row;
            if (iVisibleRow >= 0)
                row = Min(iVisibleRow, MdcaCount() - 1);
            else if (iRows.At(row) != iSelection)
                row = 0;
            list->SetCurrentItemIndex(row);
            }
        list->SetListBoxObserver(this);
        }
    void PostLayoutDynInitL()
        {
        if (MdcaCount() && iTopRow >= 0)
            List()->SetTopItemIndex(Min(iTopRow, Max(0, MdcaCount() - 10)));
        }
    TKeyResponse OfferKeyEventL(const TKeyEvent& key, TEventCode type)
        {
        if (type == EEventKey)
            {
            if (key.iScanCode == EStdKeyDelete || key.iScanCode == EStdKeyBackspace)
                {
                TryExitL(KPlaylistDelete);
                return EKeyWasConsumed;
                }
            if (!(key.iModifiers & EModifierCtrl))
                {
                switch (key.iCode)
                    {
                    case EKeyEscape: TryExitL(EEikBidCancel); return EKeyWasConsumed;
                    case EKeyEnter: TryExitL(EEikBidOk); return EKeyWasConsumed;
                    case EKeyBackspace:
                    case EKeyDelete: TryExitL(KPlaylistDelete); return EKeyWasConsumed;
                    }
                }
            const TInt letter = PlaylistControlLetter(key);
            const TBool shifted = (key.iModifiers & EModifierShift) != 0;
            if (letter == 'X' && !shifted && !(key.iModifiers & EModifierAlt))
                {
                TryExitL(KPlaylistClear);
                return EKeyWasConsumed;
                }
            if (letter == 'I' || (letter == 'F' && !shifted))
                {
                TryExitL(letter == 'F' ? KPlaylistSearch : shifted ? KPlaylistAddFolder : KPlaylistAddFile);
                return EKeyWasConsumed;
                }
            if (!(key.iModifiers & (EModifierCtrl | EModifierAlt)) && TChar(key.iCode).IsAlpha())
                {
                JumpToLetter(key.iCode);
                return EKeyWasConsumed;
                }
            }
        return CEikDialog::OfferKeyEventL(key, type);
        }
    void JumpToLetter(TInt code)
        {
        const TInt count = MdcaCount();
        if (!count) return;
        TBuf<1> letter;
        letter.Append(TChar(code));
        CEikTextListBox* list = List();
        TInt row = list->CurrentItemIndex();
        for (TInt visited = 0; visited < count; ++visited)
            {
            if (++row == count) row = 0;
            TFileName label;
            TrackLabel(iQueue.At(iRows.At(row)), label);
            if (!label.Length() || label.Left(1).CompareF(letter) != 0) continue;
            list->SetCurrentItemIndex(row);
            list->ScrollToMakeItemVisible(row);
            list->DrawNow();
            return;
            }
        }
    TBool OkToExitL(TInt button)
        {
        if (button == KPlaylistClear && !iQueue.Count()) return EFalse;
        const TInt row = List()->CurrentItemIndex();
        iVisibleRow = row;
        iTopRow = List()->TopItemIndex();
        iAction = button;
        if (button == EEikBidOk || button == KPlaylistDelete)
            {
            if (row < 0 || row >= MdcaCount()) return EFalse;
            iSelection = iRows.At(row);
            }
        return ETrue;
        }
    void HandleListBoxEventL(CEikListBox*, TListBoxEvent event)
        {
        if (event == EEventEnterKeyPressed || event == EEventItemDoubleClicked)
            TryExitL(EEikBidOk);
        }
    const CArrayFixFlat<TFileName>& iQueue;
    const CArrayFixFlat<TInt>& iRows;
    TInt& iSelection;
    TInt& iAction;
    TInt& iVisibleRow;
    TInt& iTopRow;
    TInt iPlaying;
    const TDesC& iSearch;
    mutable TFileName iRowText;
    };

class CVolumeMixerDialog : public CEikDialog
    {
public:
    explicit CVolumeMixerDialog(TPlayback& state) : iState(state) {}
private:
    CEikNumberEditor* Editor(TInt id) { return static_cast<CEikNumberEditor*>(Control(id)); }
    void PreLayoutDynInitL()
        {
        Editor(KMixerAy)->SetNumber(iState.iAyVolume);
        Editor(KMixerBeeper)->SetNumber(iState.iBeeperVolume);
        }
    TBool OkToExitL(TInt button)
        {
        if (button == EEikBidOk)
            {
            const MixerLevels levels = {Editor(KMixerAy)->Number(), Editor(KMixerBeeper)->Number()};
            iState.SetMix(restoreMixerLevels(levels));
            }
        return ETrue;
        }
    TPlayback& iState;
    };

class CPlaylistTextDialog : public CEikDialog
    {
public:
    explicit CPlaylistTextDialog(TDes& text) : iText(text) {}
private:
    CEikEdwin* Editor() { return static_cast<CEikEdwin*>(Control(KPlaylistText)); }
    void PreLayoutDynInitL() { Editor()->SetTextL(&iText); }
    TBool OkToExitL(TInt button)
        {
        if (button == EEikBidOk) Editor()->GetText(iText);
        return ETrue;
        }
    TDes& iText;
    };

class CPlaylistFolderDialog : public CEikDialog
    {
public:
    explicit CPlaylistFolderDialog(TFileName& path) : iPath(path) {}
private:
    CEikFolderNameSelector* Folder() { return static_cast<CEikFolderNameSelector*>(Control(KPlaylistFolder)); }
    void PreLayoutDynInitL()
        {
        CEikDriveNameSelector* drive = static_cast<CEikDriveNameSelector*>(Control(KPlaylistDrive));
        CEikFolderNameSelector* folder = Folder();
        drive->SetFileSelectionObserver(folder);
        TRAPD(error, drive->SetFullNameL(iPath); folder->SetFullNameL(iPath));
        if (error != KErrNone)
            {
            drive->SetFullNameL(_L("C:\\"));
            folder->SetFullNameL(_L("C:\\"));
            }
        }
    TBool OkToExitL(TInt button)
        {
        if (button == EEikBidOk) iPath = Folder()->FullName();
        return ETrue;
        }
    TFileName& iPath;
    };

void CMusicUi::PlaylistL()
    {
    if (!iQueue) iQueue = new(ELeave) CArrayFixFlat<TFileName>(16);
    const TBool wasPolling = iPoll->IsActive();
    if (wasPolling) iPoll->Cancel();
    TRAPD(error, EditPlaylistL());
    if (wasPolling) iPoll->Start(100000, 100000, TCallBack(PollThread, this));
    User::LeaveIfError(error);
    }

void CMusicUi::EditPlaylistL()
    {
    TInt& visibleRow = iPlaylistRow;
    TInt& topRow = iPlaylistTop;
    for (;;)
        {
        CArrayFixFlat<TInt>* rows = new(ELeave) CArrayFixFlat<TInt>(16);
        CleanupStack::PushL(rows);
        for (TInt i = 0; i < iQueue->Count(); ++i)
            {
            TFileName label;
            TrackLabel(iQueue->At(i), label);
            if (iPlaylistSearch.Length() && label.FindF(iPlaylistSearch) == KErrNotFound)
                continue;
            rows->AppendL(i);
            }
        TInt selection = iQueueIndex;
        TInt action = EEikBidCancel;
        const TInt playing = Active() && iState.iAction != EStopAudio &&
            !WantsPause() && iQueueIndex < iQueue->Count() &&
            iQueue->At(iQueueIndex).CompareF(iState.iPath) == 0 ? iQueueIndex : -1;
        CPlaylistDialog* dialog = new(ELeave) CPlaylistDialog(*iQueue, *rows, selection, action,
            visibleRow, topRow, playing, iPlaylistSearch);
        dialog->ExecuteLD(R_PLAYER_PLAYLIST);
        CleanupStack::PopAndDestroy();
        switch (action)
            {
            case EEikBidOk:
                if (iShuffle) iShuffleQueue.Select(iQueue->Count(), iQueueIndex, selection);
                SelectTrack(selection);
                return;
            case KPlaylistDelete: RemovePlaylistEntry(selection); break;
            case KPlaylistClear: ClearPlaylistL(); break;
            case KPlaylistAddFolder:
                {
                const TInt oldCount = iQueue->Count();
                AppendPlaylistL(ETrue);
                if (iQueue->Count() > oldCount)
                    {
                    iPlaylistSearch.Zero();
                    visibleRow = topRow = -1;
                    }
                break;
                }
            case KPlaylistAddFile: AppendPlaylistL(EFalse); break;
            case KPlaylistSearch:
                {
                visibleRow = topRow = -1;
                SearchPlaylistL();
                break;
                }
            default: return;
            }
        }
    }

void CMusicUi::SearchPlaylistL()
    {
    CPlaylistTextDialog* editor = new(ELeave) CPlaylistTextDialog(iPlaylistSearch);
    editor->ExecuteLD(R_PLAYLIST_SEARCH);
    iPlaylistSearch.Trim();
    }

void CMusicUi::RemovePlaylistEntry(TInt index)
    {
    if (index < 0 || index >= iQueue->Count()) return;
    iQueue->Delete(index);
    iShuffleQueue.Reset();
    if (index < iQueueIndex)
        {
        --iQueueIndex;
        return;
        }
    if (index != iQueueIndex) return;

    iNavigateOnStop = EFalse;
    if (Active()) Stop();
    iState.iElapsedSeconds = 0;
    iState.iTotalSeconds = -1;
    if (!iQueue->Count())
        {
        iQueueIndex = 0;
        iTrack.Zero();
        }
    else
        {
        iQueueIndex = Min(index, iQueue->Count() - 1);
        iTrack.Copy(iQueue->At(iQueueIndex));
        }
    if (!Active()) iStatus.Copy(_L("Ready"));
    }

void CMusicUi::ClearPlaylistL()
    {
    CEikDialog* confirm = new(ELeave) CEikDialog;
    if (!confirm->ExecuteLD(R_PLAYLIST_CLEAR)) return;

    iNavigateOnStop = EFalse;
    Stop();
    iQueue->Reset();
    ResetPlaylistPosition();
    iQueueIndex = 0;
    iTrack.Zero();
    iState.iElapsedSeconds = 0;
    iState.iTotalSeconds = -1;
    if (!Active()) iStatus.Copy(_L("Ready"));
    }

static const TInt KPlaylistLimit = TShuffleQueue::KTrackLimit;
static const TInt KM3uBytes = KPlaylistLimit * 258 + 8;

static void AppendUniqueL(CArrayFixFlat<TFileName>& queue, const TFileName& name)
    {
    if (queue.Count() >= KPlaylistLimit) return;
    for (TInt i = 0; i < queue.Count(); ++i)
        if (queue.At(i).CompareF(name) == 0) return;
    queue.AppendL(name);
    }

// Adds a file to the playlist, expanding a multi-song .ay into one entry per song.
static void AppendFileUniqueL(RFs& fs, CArrayFixFlat<TFileName>& queue, const TFileName& file)
    {
    CArrayFixFlat<TFileName>* group = new(ELeave) CArrayFixFlat<TFileName>(4);
    CleanupStack::PushL(group);
    TInt count = 0;
    AppendTrackEntriesL(fs, *group, file, KPlaylistLimit, count);
    for (TInt i = 0; i < group->Count(); ++i)
        AppendUniqueL(queue, group->At(i));
    CleanupStack::PopAndDestroy();
    }

void CMusicUi::AppendPlaylistL(TBool folder)
    {
    if (!iQueue) iQueue = new(ELeave) CArrayFixFlat<TFileName>(16);
    TFileName path(iLastFolder);
    if (!path.Length()) path.Copy(_L("C:\\"));
    if (!folder)
        {
        CEikFileOpenDialog* picker = new(ELeave) CEikFileOpenDialog(&path);
        if (!picker->ExecuteLD(R_EIK_DIALOG_FILE_OPEN)) return;
        const TParsePtrC parsed(path);
        iLastFolder.Copy(parsed.DriveAndPath());
        if (TrackFormat(path) == EUnsupported)
            {
            iEikonEnv->InfoMsg(_L("Unsupported music file"));
            return;
            }
        AppendFileUniqueL(iEikonEnv->FsSession(), *iQueue, path);
        }
    else
        {
        CPlaylistFolderDialog* picker = new(ELeave) CPlaylistFolderDialog(path);
        if (!picker->ExecuteLD(R_PLAYLIST_FOLDER)) return;
        if (!path.Length() || path.Length() > path.MaxLength() - 2)
            {
            iEikonEnv->InfoMsg(_L("Could not read the music folder."));
            return;
            }
        if (path[path.Length() - 1] != '\\') path.Append('\\');
        TFileName pattern(path);
        pattern.Append('*');
        CDir* files = 0;
        const TInt error = iEikonEnv->FsSession().GetDir(pattern, KEntryAttNormal, ESortByName, files);
        if (error != KErrNone)
            {
            delete files;
            iEikonEnv->InfoMsg(_L("Could not read the music folder."));
            return;
            }
        iLastFolder.Copy(path);
        CleanupStack::PushL(files);
        for (TInt i = 0; i < files->Count() && iQueue->Count() < KPlaylistLimit; ++i)
            {
            const TDesC& name = (*files)[i].iName;
            if (TrackFormat(name) == EUnsupported || name.Length() > path.MaxLength() - iLastFolder.Length())
                continue;
            path.Copy(iLastFolder);
            path.Append(name);
            AppendFileUniqueL(iEikonEnv->FsSession(), *iQueue, path);
            }
        CleanupStack::PopAndDestroy();
        }
    if (!iTrack.Length() && iQueue->Count())
        {
        iQueueIndex = 0;
        iTrack = iQueue->At(0);
        iStatus.Copy(_L("Ready"));
        }
    }

void CMusicUi::PlaylistFileL(TBool save)
    {
    if (!save && Active())
        {
        iEikonEnv->InfoMsg(_L("Stop before loading a playlist"));
        return;
        }
    TFileName path(iLastFolder);
    if (!path.Length()) path.Copy(_L("C:\\"));
    RFs& fs = iEikonEnv->FsSession();
    RFile file;
    if (save)
        {
        if (!iQueue || !iQueue->Count()) return;
        if (path.Length() + 13 <= path.MaxLength()) path.Append(_L("PatiSonic.m3u"));
        CEikFileSaveAsDialog* picker = new(ELeave) CEikFileSaveAsDialog(&path);
        if (!picker->ExecuteLD(R_EIK_DIALOG_FILE_SAVEAS)) return;
        TParsePtrC parsed(path);
        if (parsed.Ext().CompareF(_L(".m3u")) != 0)
            {
            if (parsed.Ext().Length() || path.Length() + 4 > path.MaxLength())
                {
                iEikonEnv->InfoMsg(_L("Use the .m3u extension"));
                return;
                }
            path.Append(_L(".m3u"));
            }
        User::LeaveIfError(file.Replace(fs, path, EFileWrite));
        TInt error = file.Write(_L8("#EXTM3U\r\n"));
        for (TInt i = 0; error == KErrNone && i < iQueue->Count(); ++i)
            {
            TBuf8<258> line;
            line.Copy(iQueue->At(i));
            line.Append(_L8("\r\n"));
            error = file.Write(line);
            }
        file.Close();
        User::LeaveIfError(error);
        return;
        }

    CEikFileOpenDialog* picker = new(ELeave) CEikFileOpenDialog(&path);
    if (!picker->ExecuteLD(R_EIK_DIALOG_FILE_OPEN)) return;
    TParsePtrC parsed(path);
    if (parsed.Ext().CompareF(_L(".m3u")) != 0)
        {
        iEikonEnv->InfoMsg(_L("Choose an M3U file"));
        return;
        }
    User::LeaveIfError(file.Open(fs, path, EFileRead));
    CleanupClosePushL(file);
    TInt size = 0;
    User::LeaveIfError(file.Size(size));
    if (size > KM3uBytes) User::Leave(KErrTooBig);
    HBufC8* input = HBufC8::NewLC(size);
    TPtr8 bytes(input->Des());
    User::LeaveIfError(file.Read(bytes));
    CArrayFixFlat<TFileName>* loaded = new(ELeave) CArrayFixFlat<TFileName>(16);
    CleanupStack::PushL(loaded);
    for (TInt start = 0; start < bytes.Length() && loaded->Count() < KPlaylistLimit; )
        {
        TInt end = start;
        while (end < bytes.Length() && bytes[end] != '\r' && bytes[end] != '\n') ++end;
        const TPtrC8 line = bytes.Mid(start, end - start);
        start = end + 1;
        if (!line.Length() || line[0] == '#' || line.Length() > path.MaxLength()) continue;
        TFileName item;
        item.Copy(line);
        item.Trim();
        for (TInt i = 0; i < item.Length(); ++i)
            if (item[i] == '/') item[i] = '\\';
        if (item.Length() < 2 || item[1] != ':')
            {
            const TPtrC base = item.Length() && item[0] == '\\' ?
                parsed.Drive() : parsed.DriveAndPath();
            if (base.Length() + item.Length() > item.MaxLength()) continue;
            item.Insert(0, base);
            }
        TEntry entry;
        if (TrackFormat(item) != EUnsupported && fs.Entry(TrackFile(item), entry) == KErrNone && !entry.IsDir())
            {
            // A plain .ay line stands for all its songs; an explicit "?N" line keeps just that song.
            TInt count = 0;
            if (TrackSong(item)) { if (loaded->Count() < KPlaylistLimit) loaded->AppendL(item); }
            else AppendTrackEntriesL(fs, *loaded, item, KPlaylistLimit, count);
            }
        }
    CleanupStack::Pop();
    CleanupStack::PopAndDestroy(2);
    if (!loaded->Count())
        {
        delete loaded;
        iEikonEnv->InfoMsg(_L("No available music in playlist"));
        return;
        }
    iLastFolder.Copy(parsed.DriveAndPath());
    delete iQueue;
    iQueue = loaded;
    ResetPlaylistPosition();
    iQueueIndex = 0;
    iTrack = iQueue->At(0);
    iPlaylistSearch.Zero();
    iState.iElapsedSeconds = 0;
    iState.iTotalSeconds = -1;
    iStatus.Copy(_L("Ready"));
    }

void CMusicUi::Navigate(TInt direction)
    {
    if (!iQueue || !iQueue->Count())
        {
        iStatus.Copy(_L("Open a music file first."));
        return;
        }
    TInt next = iShuffle ? iShuffleQueue.Step(iQueue->Count(), iQueueIndex, direction) : iQueueIndex + direction;
    if (next < 0)
        next = iQueue->Count() - 1;
    else if (next >= iQueue->Count())
        next = 0;
    SelectTrack(next);
    }

void CMusicUi::SelectTrack(TInt next)
    {
    if (next == iQueueIndex)
        return;
    iQueueIndex = next;
    iTrack = iQueue->At(iQueueIndex);
    if (Active())
        {
        iNavigateOnStop = ETrue;
        iState.iAction = EStopAudio;
        iStatus.Copy(_L("Switching track..."));
        }
    else
        {
        iStatus.Copy(_L("Ready"));
        }
    }

void CMusicUi::Stop()
    {
    if (Active())
        {
        iState.iAction = EStopAudio;
        iStatus.Copy(_L("Stopping"));
        }
    }

TInt CMusicUi::PollThread(TAny* self)
    {
    static_cast<CMusicUi*>(self)->Update();
    return 0;
    }

static void FormatClock(TInt seconds, TBuf<16>& text)
    {
    if (seconds < 0) seconds = 0;
    text.Format(_L("%d:%02d"), seconds / 60, seconds % 60);
    }

void CMusicUi::Update()
    {
    if (iClosing && iThread.ExitType() == EExitPending && ++iClosePolls >= 50)
        {
        // A stalled driver can block cancel or close after resume. Keep
        // the UI responsive and terminate only the private audio worker.
        iThread.Kill(KErrTimedOut);
        }
    if (iThread.ExitType() != EExitPending)
        {
        iPoll->Cancel();
        const TInt result = iThread.ExitReason();
        const TExitType exit = iThread.ExitType();
        if (exit == EExitPanic)
            {
            TExitCategoryName category = iThread.ExitCategory();
            iStatus.Format(_L("Audio panic: %S %d"), &category, result);
            }
        else if (result != KErrNone)
            iStatus.Format(_L("Playback error %d. See C:\\netbook-player.log"), result);
        else
            iStatus.Copy(iState.iAction == EStopAudio ? _L("Stopped") : _L("Finished"));
        iThread.Close();
        iWorkerActive = EFalse;
        for (TInt channel = 0; channel < 4; ++channel)
            iState.iChannelLevel[channel] = 0;
        if (iClosing)
            {
            Exit();
            return;
            }
        if (iPendingOpen.Length())
            {
            const TFileName path(iPendingOpen);
            iPendingOpen.Zero();
            TBool loaded = EFalse;
            TRAPD(loadError, loaded = LoadTrackL(path));
            if (loaded) StartTrack();
            else if (loadError != KErrNone)
                iStatus.Format(_L("Open error %d"), loadError);
            Refresh();
            return;
            }
        if (iNavigateOnStop)
            {
            iNavigateOnStop = EFalse;
            StartTrack();
            Refresh();
            return;
            }
        if (result == KErrNone && iState.iCompleted && iState.iAction == EPlayAudio &&
            iQueue && (iShuffle ? iQueue->Count() > 1 : iQueueIndex + 1 < iQueue->Count()))
            {
            iQueueIndex = iShuffle ? iShuffleQueue.Step(iQueue->Count(), iQueueIndex, 1) : iQueueIndex + 1;
            iTrack = iQueue->At(iQueueIndex);
            StartTrack();
            Refresh();
            return;
            }
        }
    else if (iState.iAction != EStopAudio)
        {
        const TPtrC label = iState.iPaused ? _L("Paused") :
            (WantsPause() ? _L("Pausing") : _L("Playing"));
        iStatus.Copy(label);
        }
    else
        return;
    Refresh();
    }

void CMusicUi::ShowPsgProperties()
    {
    const TUint status = Active() ? iState.iActivePsg : 0;
    if (!status)
        {
        iEikonEnv->InfoMsg(_L("No active PSG playback."));
        return;
        }
    const TPtrC chip = psgStatusChip(status) == KPsgChipYm2149 ? _L("YM2149") : _L("AY-3-8910/8912");
    const TPtrC reasons[] = {_L("Manual"), _L("Auto - metadata"), _L("Auto - machine"),
                            _L("Auto - convention"), _L("Auto - fallback")};
    const TPtrC clock = psgStatusClockOverridden(status) ? _L("preset") : _L("auto");
    TBuf<80> detail;
    detail.Format(_L("%S | %u Hz (%S) | %S"), &chip, psgStatusClock(status), &clock,
                  &reasons[psgStatusReason(status)]);
    iEikonEnv->AlertWin(_L("Effective PSG hardware"), detail);
    }

void CMusicUi::DynInitMenuPaneL(TInt resource, CEikMenuPane* pane)
    {
    switch (resource)
        {
        case R_MUSIC_FILE:
            pane->SetItemDimmed(EPlayerPsgInfo, !Active() || !iState.iActivePsg);
            pane->SetItemDimmed(EPlayerLoadPlaylist, Active());
            pane->SetItemDimmed(EPlayerSavePlaylist, !iQueue || !iQueue->Count());
            break;
        case R_MUSIC_PLAYBACK:
            pane->SetItemDimmed(EPlayerPlay, !iQueue || !iQueue->Count());
            pane->SetItemDimmed(EPlayerStop, !Active());
            pane->SetItemButtonState(EPlayerMute, iMuted ? EEikMenuItemSymbolOn : 0);
            break;
        case R_MUSIC_PLAYLIST:
            pane->SetItemDimmed(EPlayerPrevious, !iQueue || !iQueue->Count());
            pane->SetItemDimmed(EPlayerNext, !iQueue || !iQueue->Count());
            pane->SetItemButtonState(EPlayerShuffle, Shuffle() ? EEikMenuItemSymbolOn : 0);
            break;
        case R_MIXER_PROFILES:
            {
            const TInt activeProfile = EPlayerMixerBalanced + mixerProfile(iState.Mix());
            for (TInt command = EPlayerMixerBalanced; command <= EPlayerMixerCustom; ++command)
                pane->SetItemButtonState(command, command == activeProfile ? EEikMenuItemSymbolOn : 0);
            break;
            }
        case R_PSG_CHIP:
            for (TInt command = EPlayerChipAuto; command <= EPlayerChipYm; ++command)
                pane->SetItemButtonState(command, command == EPlayerChipAuto + iPendingPsg.requested ? EEikMenuItemSymbolOn : 0);
            break;
        case R_PSG_FALLBACK:
            pane->SetItemButtonState(EPlayerFallbackAy, iPendingPsg.fallback == KPsgChipAy ? EEikMenuItemSymbolOn : 0);
            pane->SetItemButtonState(EPlayerFallbackYm, iPendingPsg.fallback == KPsgChipYm2149 ? EEikMenuItemSymbolOn : 0);
            break;
        case R_PSG_CLOCK:
            for (TInt command = EPlayerClockAuto; command <= EPlayerClockAtari; ++command)
                pane->SetItemButtonState(command, command == EPlayerClockAuto + iPendingPsg.clock ? EEikMenuItemSymbolOn : 0);
            break;
        case R_MUSIC_SETTINGS:
            pane->SetItemButtonState(EPlayerAlwaysOnTop, iAlwaysOnTop ? EEikMenuItemSymbolOn : 0);
            pane->SetItemButtonState(EPlayerQuality, Filtered() ? EEikMenuItemSymbolOn : 0);
            pane->SetItemDimmed(EPlayerQuality, Active());
            break;
        }
    }

void CMusicUi::SetVolume(TInt direction)
    {
    if (iMuted)
        {
        iState.iVolume = iPreMuteVolume;
        iMuted = EFalse;
        }
    iState.ChangeVolume(direction);
    }

void CMusicUi::ToggleMute()
    {
    if (iMuted)
        {
        iState.iVolume = iPreMuteVolume;
        iMuted = EFalse;
        }
    else if (iState.iVolume > 0)
        {
        iPreMuteVolume = iState.iVolume;
        iState.iVolume = 0;
        iMuted = ETrue;
        }
    }

void CMusicUi::HandleCommandL(TInt command)
    {
    TBool psgSetting = ETrue;
    if (command >= EPlayerChipAuto && command <= EPlayerChipYm)
        iPendingPsg.requested = static_cast<PsgChip>(command - EPlayerChipAuto);
    else if (command == EPlayerFallbackAy || command == EPlayerFallbackYm)
        iPendingPsg.fallback = command == EPlayerFallbackYm ? KPsgChipYm2149 : KPsgChipAy;
    else if (command >= EPlayerClockAuto && command <= EPlayerClockAtari)
        iPendingPsg.clock = static_cast<PsgClockPreset>(command - EPlayerClockAuto);
    else
        psgSetting = EFalse;
    if (psgSetting)
        {
        if (Active()) iEikonEnv->InfoMsg(_L("Applies on the next playback start."));
        return;
        }
    switch (command)
        {
        case EPlayerOpen: OpenL(); break;
        case EPlayerPsgInfo: ShowPsgProperties(); break;
        case EPlayerPlaylist: PlaylistL(); break;
        case EPlayerLoadPlaylist: PlaylistFileL(EFalse); break;
        case EPlayerSavePlaylist: PlaylistFileL(ETrue); break;
        case EPlayerSearchPlaylist: SearchPlaylistL(); PlaylistL(); break;
        case EPlayerAlwaysOnTop: iAlwaysOnTop = !iAlwaysOnTop; break;
        case EPlayerShuffle: iShuffle = !iShuffle; iShuffleQueue.Reset(); break;
        case EPlayerPrevious: Navigate(-1); break;
        case EPlayerNext: Navigate(1); break;
        case EPlayerPlay: PlayPause(); break;
        case EPlayerStop: Stop(); break;
        case EPlayerVolumeDown: SetVolume(-1); break;
        case EPlayerVolumeUp: SetVolume(1); break;
        case EPlayerMute: ToggleMute(); break;
        case EPlayerMixerBalanced:
        case EPlayerMixerSpectrum:
        case EPlayerMixerFuse:
        case EPlayerMixerAy:
        case EPlayerMixerBeeper:
            iState.SetMix(mixerPreset(static_cast<MixerProfile>(command - EPlayerMixerBalanced)));
            break;
        case EPlayerMixerCustom:
            {
            CVolumeMixerDialog* dialog = new(ELeave) CVolumeMixerDialog(iState);
            dialog->ExecuteLD(R_PLAYER_VOLUME_MIXER);
            break;
            }
        case EPlayerQuality:
            if (Active())
                iEikonEnv->InfoMsg(_L("Stop before changing the audio mode."));
            else
                iState.iFiltered = !iState.iFiltered;
            break;
        case EPlayerAbout:
            {
            CEikDialog* about = new(ELeave) CEikDialog;
            about->ExecuteLD(R_PATISONIC_ABOUT);
            CEikDialog* licences = new(ELeave) CEikDialog;
            licences->ExecuteLD(R_PATISONIC_LICENCES);
            break;
            }
        case EEikCmdExit:
            if (!iClosing) SaveSettings();
            if (Active())
                {
                iClosing = ETrue;
                Stop();
                if (!iPoll->IsActive())
                    iPoll->Start(100000, 100000, TCallBack(PollThread, this));
                }
            else
                {
                Exit();
                return;
                }
            break;
        }
    Refresh();
    }

class CMusicDocument : public CEikDocument
    {
public:
    explicit CMusicDocument(CEikApplication& aApp) : CEikDocument(aApp) {}
private:
    CEikAppUi* CreateAppUiL() { return new(ELeave) CMusicUi; }
    };

class CMusicApplication : public CEikApplication
    {
private:
    TUid AppDllUid() const { return KPlayerUid; }
    CApaDocument* CreateDocumentL() { return new(ELeave) CMusicDocument(*this); }
    };

EXPORT_C CApaApplication* NewApplication() { return new CMusicApplication; }
GLDEF_C TInt E32Dll(TDllReason) { return KErrNone; }
