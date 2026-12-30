/////////////////////////////////////////////////////////////////////////////
// Copyright:   (C) 2008-19 Cesar Mauri Loba - CREA Software Systems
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
#ifndef CRVCAMERA_CV_H_
#define CRVCAMERA_CV_H_

#include "crvcamera.h"

#if defined(_WIN32)

// Windows capture backend built on the OpenCV 4 C++ VideoCapture API.
// It negotiates the best capture mode (preferring 1920x1080@60) and delivers
// frames at the native capture resolution. The capture thread feeds those
// frames to the tracking pipeline unchanged and only downscales the GUI
// preview (or the tracking frame when adaptive downscaling is triggered).
class CCameraCV : public CCamera
{	
public:
	enum { MAX_CV_DEVICES= 10, MAX_DEVICE_NAME= 256 };
	CCameraCV(int cameraId= -1, unsigned int width= 320, 
              unsigned int height= 240, float fr= 30.0f);
	virtual ~CCameraCV (void);

protected:
	virtual bool DoOpen();
	virtual void DoClose();	
	virtual IplImage *DoQueryFrame();

public:
	static int GetNumDevices();
	static char *GetDeviceName (unsigned int id);
	virtual float GetNominalFrameRate () const;
	virtual void GetPreviewSize (int& width, int& height) const;
	virtual bool GetAdaptiveTracking () const;
	virtual double GetProcessingBudgetMs () const;

private:
	struct Impl;
	Impl* m_pImpl;
	int m_Id;
	unsigned int m_Width, m_Height;
	float m_FrameRate;
	static bool g_cvInitialized;
	static int g_numDevices;
	static char g_deviceNames[MAX_CV_DEVICES][MAX_DEVICE_NAME];
};

#else

typedef struct CvCapture CvCapture;

class CCameraCV : public CCamera
{	
public:
	enum { MAX_CV_DEVICES= 10 };
	CCameraCV(int cameraId= -1, unsigned int width= 320, 
              unsigned int height= 240, float fr= 30.0f);
	virtual ~CCameraCV (void);

protected:
	virtual bool DoOpen();
	virtual void DoClose();	
	virtual IplImage *DoQueryFrame();

public:
	static int GetNumDevices();
	static char *GetDeviceName (unsigned int id);

private:
	int m_Id;
	unsigned int m_Width, m_Height;
	float m_FrameRate;
	CvCapture* m_pCvCapture;
	static bool g_cvInitialized;
	static int g_numDevices;
	static char g_deviceNames[MAX_CV_DEVICES][50];
};

#endif

#endif
