/////////////////////////////////////////////////////////////////////////////
// Name:        capturethread.cpp
// Purpose:		
// Author:      Cesar Mauri Loba (cesar at crea-si dot com)
// Modified by: 
// Created:     
// Copyright:   (C) 2008 Cesar Mauri Loba - CREA Software Systems
// 
//  This program is free software: you can redistribute it and/or modify
//  it under the terms of the GNU General Public License as published by
//  the Free Software Foundation, either version 3 of the License, or
//  (at your option) any later version.
//
//  This program is distributed in the hope that it will be useful,
//  but WITHOUT ANY WARRANTY; without even the implied warranty of
//  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//  GNU General Public License for more details.
//
//  You should have received a copy of the GNU General Public License
//  along with this program.  If not, see <http://www.gnu.org/licenses/>.
/////////////////////////////////////////////////////////////////////////////

#ifdef __GNUG__
#pragma implementation
#pragma interface
#endif

#ifndef  WX_PRECOMP
  #include "wx/wx.h"
#endif //precompiled headers

#include <opencv2/opencv.hpp>
#include <opencv2/core/core_c.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <functional>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "capturethread.h"
#include "crvcamera.h"
#include "camwindow.h"
#include "simplelog.h"

// ---------------------------------------------------------------------------
// Community build: native-resolution tracking with adaptive downscaling.
//
//  * The camera returns full resolution frames (e.g. 1920x1080 from a
//    1080p60 webcam).
//  * The tracking pipeline receives those frames unchanged by default. This
//    gives the face detector and the optical-flow feature tracker much more
//    detail than the old fixed 320x240 working image.
//  * The camera preview window is decoupled from that: it always receives a
//    small (320x240 by default) downscaled copy so the GUI does not balloon
//    to 1080p and the per-paint cost stays constant.
//  * If the measured processing time per frame consistently exceeds 85% of
//    the capture frame interval, the tracking resolution is stepped down
//    through a ladder (e.g. 1080 -> 900 -> 720 -> 600 -> 480 -> 360 -> 300
//    -> 240 lines) while the camera keeps capturing at the negotiated mode.
//    It never steps back up automatically, which avoids oscillation.
// ---------------------------------------------------------------------------

namespace {

struct BgrFrame
{
	IplImage* hdr;
	BgrFrame() : hdr(cvCreateImageHeader(cvSize(1, 1), IPL_DEPTH_8U, 3)) {}
	~BgrFrame() { if (hdr) cvReleaseImageHeader(&hdr); }

	IplImage* Wrap(const cv::Mat& m)
	{
		if (!hdr) hdr= cvCreateImageHeader(cvSize(m.cols, m.rows), IPL_DEPTH_8U, 3);
		hdr->nChannels= 3;
		hdr->depth= IPL_DEPTH_8U;
		hdr->width= m.cols;
		hdr->height= m.rows;
		hdr->widthStep= (int)m.step;
		hdr->imageSize= (int)(m.step * m.rows);
		hdr->imageData= (char*)m.data;
		hdr->imageDataOrigin= hdr->imageData;
		hdr->origin= 0;
		hdr->dataOrder= 0;
		hdr->align= 4;
		hdr->channelSeq[0]= 'B'; hdr->channelSeq[1]= 'G'; hdr->channelSeq[2]= 'R'; hdr->channelSeq[3]= 0;
		hdr->colorModel[0]= 'R'; hdr->colorModel[1]= 'G'; hdr->colorModel[2]= 'B'; hdr->colorModel[3]= 0;
		return hdr;
	}
};

int RoundEven(int v) { return (v + 1) & ~1; }

int TrackWidthFor(int nativeW, int nativeH, int trackH)
{
	int w= (int)((double)nativeW * (double)trackH / (double)nativeH + 0.5);
	w= RoundEven(w);
	if (w < 80) w= 80;
	if (w > nativeW) w= nativeW;
	return w;
}

std::vector<int> BuildHeightLadder(int nativeH)
{
	std::vector<int> h;
	h.push_back(nativeH);
	if (nativeH > 240) {
		static const double factors[]= {0.8333, 0.6667, 0.5556, 0.4444, 0.3333, 0.2778, 0.2222};
		for (size_t i= 0; i < sizeof(factors)/sizeof(factors[0]); ++i) {
			int v= RoundEven((int)(nativeH * factors[i] + 0.5));
			if (v >= 240) h.push_back(v);
		}
		h.push_back(240);
	}
	std::sort(h.begin(), h.end(), std::greater<int>());
	std::vector<int> f;
	for (size_t i= 0; i < h.size(); ++i) {
		if (f.empty() || f.back() - h[i] >= 8) f.push_back(h[i]);
	}
	if (nativeH > 240 && f.back() > 240) f.push_back(240);
	return f;
}

void TrackLog(const char* fmt, ...)
{
	char msg[768];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(msg, sizeof(msg), fmt, ap);
	va_end(ap);

	SLOG_INFO("eviacam-tracker: %s", msg);

#ifdef _WIN32
	char tmp[MAX_PATH];
	DWORD n= GetTempPathA(MAX_PATH, tmp);
	if (n == 0 || n >= MAX_PATH) return;
	std::string path(tmp, n);
	path+= "eviacam-camera.log";
	FILE* f= fopen(path.c_str(), "a");
	if (!f) return;
	SYSTEMTIME st;
	GetLocalTime(&st);
	fprintf(f, "[tracker] %04d-%02d-%02d %02d:%02d:%02d  %s\n",
		st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, msg);
	fclose(f);
#else
	(void)msg;
#endif
}

} // namespace

// Constructor
CCaptureThread::CCaptureThread (CCamera *pCamera, CCamWindow *pCamWindow, 
						CProcessImage *pProcessImage, wxThreadKind kind) : wxThread (kind)
{
	assert (pCamera!= NULL);
	m_pCamera= pCamera;
	m_pCamWindow= pCamWindow;
	m_pProcessImage= pProcessImage;
	m_Life = true;
}

// Destructor
CCaptureThread::~CCaptureThread ()
{
}

wxThreadError CCaptureThread::Create(unsigned int stackSize)
{
	if (m_pCamera== NULL) return wxTHREAD_NO_RESOURCE;
	//if (!m_pCamera->Open()) return wxTHREAD_NO_RESOURCE;

	return wxThread::Create (stackSize);
}

wxThread::ExitCode CCaptureThread::Entry( )
{
	// Camera shold be opened inside calling thread
	if (!m_pCamera->Open())
	{
		// This code never should be reached, but it may happen: there is a race condition between
		// testing camera availabiliy and effectively using it.
		wxMessageDialog errorMsg (NULL, _("Camera not detected. Aborting"), _("eViacam error"), wxOK | wxICON_ERROR);
		errorMsg.ShowModal();
		exit (0);
	}

	typedef std::chrono::steady_clock Clock;
	typedef std::chrono::duration<double, std::milli> Ms;

	const bool adaptiveEnabled= m_pCamera->GetAdaptiveTracking();

	BgrFrame workFrame;
	BgrFrame previewFrame;
	cv::Mat workMat;
	cv::Mat previewMat;

	int nativeW= 0, nativeH= 0;
	std::vector<int> ladder;
	int trackIdx= 0;
	int trackW= 0, trackH= 0;

	const double emaAlpha= 0.10;
	double emaProcMs= -1.0;
	int warmup= 30;
	bool overload= false;
	Clock::time_point overloadSince= Clock::now();
	Clock::time_point statusSince= Clock::now();
	int statusFrames= 0;
	double statusProcSum= 0.0;

	// Prepare the working-resolution ladder for a camera frame size.
	auto resetLadder= [&](int w, int h) {
		nativeW= w; nativeH= h;
		ladder= BuildHeightLadder(h);
		trackIdx= 0;
		trackH= ladder[0];
		trackW= TrackWidthFor(nativeW, nativeH, trackH);
		emaProcMs= -1.0;
		warmup= 30;
		overload= false;
		statusSince= Clock::now();
		statusFrames= 0;
		statusProcSum= 0.0;
	};

	// Start thread main loop
	while (m_Life)
	{
		if (TestDestroy()) break;
		
		IplImage* pImg= m_pCamera->QueryFrame();

		if (pImg== NULL) { wxMilliSleep(20); continue; } // If no result wait some time to avoid consuming all CPU

		Clock::time_point t0= Clock::now();

		if (pImg->width != nativeW || pImg->height != nativeH) {
			resetLadder(pImg->width, pImg->height);
			int pw= 320, ph= 240;
			m_pCamera->GetPreviewSize(pw, ph);
			TrackLog("camera frame %dx%d, nominal %.1f fps, preview %dx%d, adaptive tracking %s; ladder:",
				nativeW, nativeH, m_pCamera->GetNominalFrameRate(), pw, ph,
				adaptiveEnabled ? "on" : "off");
			for (size_t i= 0; i < ladder.size(); ++i) {
				TrackLog("  level %d: %dx%d", (int)i, TrackWidthFor(nativeW, nativeH, ladder[i]), ladder[i]);
			}
		}

		// Frame handed to the tracking pipeline: native resolution unless
		// adaptive downscaling has stepped down.
		IplImage* pWork= pImg;
		cv::Mat srcForWork;
		if (trackW != nativeW || trackH != nativeH) {
			srcForWork= cv::cvarrToMat(pImg);
			cv::resize(srcForWork, workMat, cv::Size(trackW, trackH), 0, 0, cv::INTER_AREA);
			pWork= workFrame.Wrap(workMat);
		}

		if (m_pProcessImage) m_pProcessImage->ProcessImage (pWork);

		// Small preview for the GUI, independent from the tracking resolution.
		if (m_pCamWindow) {
			int pw= 320, ph= 240;
			m_pCamera->GetPreviewSize(pw, ph);
			if (pImg->width == pw && pImg->height == ph) {
				m_pCamWindow->DrawCam(pImg);
			}
			else {
				cv::Mat srcForPreview= cv::cvarrToMat(pImg);
				cv::resize(srcForPreview, previewMat, cv::Size(pw, ph), 0, 0, cv::INTER_AREA);
				m_pCamWindow->DrawCam(previewFrame.Wrap(previewMat));
			}
		}

		double procMs= Ms(Clock::now() - t0).count();

		// ---- Adaptive tracking resolution ---------------------------------
		// The budget is 85% of the capture frame interval (based on the frame
		// rate measured when the camera was opened; clamped to 5..60 fps).
		// A camera that only delivers 10 fps gets a 85 ms budget instead of
		// being judged against an artificial 30 fps target.
		float nominal= m_pCamera->GetNominalFrameRate();
		if (nominal < 5.0f) nominal= 30.0f;
		if (nominal > 60.0f) nominal= 60.0f;
		double budgetMs= m_pCamera->GetProcessingBudgetMs();
		if (budgetMs <= 0.0) budgetMs= (1000.0 / (double)nominal) * 0.85;

		if (adaptiveEnabled) {
			if (warmup > 0) {
				--warmup;
				emaProcMs= procMs;
				overload= false;
			}
			else {
				emaProcMs= (emaProcMs < 0.0) ? procMs : emaProcMs * (1.0 - emaAlpha) + procMs * emaAlpha;

				bool canDowngrade= (trackIdx + 1 < (int)ladder.size());
				Clock::time_point now= Clock::now();

				if (canDowngrade && emaProcMs > budgetMs) {
					if (!overload) {
						overload= true;
						overloadSince= now;
					}
					else if (std::chrono::duration<double>(now - overloadSince).count() >= 1.2) {
						int oldW= trackW, oldH= trackH;
						++trackIdx;
						trackH= ladder[trackIdx];
						trackW= TrackWidthFor(nativeW, nativeH, trackH);
						TrackLog("processing %.2f ms/frame exceeds budget %.2f ms at %.1f fps -> tracking resolution %dx%d to %dx%d (camera capture unchanged)",
							emaProcMs, budgetMs, nominal, oldW, oldH, trackW, trackH);
						overload= false;
						warmup= 10;
						emaProcMs= -1.0;
						statusSince= Clock::now();
						statusFrames= 0;
						statusProcSum= 0.0;
					}
				}
				else {
					overload= false;
				}
			}
		}

		// Periodic health line (every ~2 s) so users and bug reports can see
		// which resolution was actually used and how much headroom is left.
		++statusFrames;
		statusProcSum+= procMs;
		Clock::time_point nowStatus= Clock::now();
		double statusElapsed= std::chrono::duration<double>(nowStatus - statusSince).count();
		if (statusElapsed >= 2.0) {
			TrackLog("tracking %dx%d (native %dx%d, adaptive %s): avg %.2f ms/frame, %.1f frames/s, budget %.2f ms%s",
				trackW, trackH, nativeW, nativeH, adaptiveEnabled ? "on" : "off",
				statusProcSum / (double)statusFrames, (double)statusFrames / statusElapsed, budgetMs,
				(trackW == nativeW && trackH == nativeH) ? " [native]" : " [reduced]");
			statusSince= nowStatus;
			statusFrames= 0;
			statusProcSum= 0.0;
		}
	}

	TrackLog("capture loop stopped");
	m_pCamera->Close();
	
	return NULL;
}
