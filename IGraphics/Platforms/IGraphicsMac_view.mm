/*
 ==============================================================================

 This file is part of the iPlug 2 library. Copyright (C) the iPlug 2 developers.

 See LICENSE.txt for  more info.

 ==============================================================================
*/

#import <QuartzCore/QuartzCore.h>

#if defined IGRAPHICS_METAL || defined IGRAPHICS_GLES2 || defined IGRAPHICS_GLES3
#import <Metal/Metal.h>
#endif

#include <vector>
#include "wdlutf8.h"

#import "IGraphicsMac_view.h"
#include "IControl.h"
#include "IPlugParameter.h"
#include "IPlugLogger.h"

using namespace iplug;
using namespace igraphics;

static int MacKeyCodeToVK(int code)
{
  switch (code)
  {
    case 51: return kVK_BACK;
    case 65: return kVK_DECIMAL;
    case 67: return kVK_MULTIPLY;
    case 69: return kVK_ADD;
    case 71: return kVK_NUMLOCK;
    case 75: return kVK_DIVIDE;
    case 76: return kVK_RETURN | 0x8000;
    case 78: return kVK_SUBTRACT;
    case 81: return kVK_SEPARATOR;
    case 82: return kVK_NUMPAD0;
    case 83: return kVK_NUMPAD1;
    case 84: return kVK_NUMPAD2;
    case 85: return kVK_NUMPAD3;
    case 86: return kVK_NUMPAD4;
    case 87: return kVK_NUMPAD5;
    case 88: return kVK_NUMPAD6;
    case 89: return kVK_NUMPAD7;
    case 91: return kVK_NUMPAD8;
    case 92: return kVK_NUMPAD9;
    case 96: return kVK_F5;
    case 97: return kVK_F6;
    case 98: return kVK_F7;
    case 99: return kVK_F3;
    case 100: return kVK_F8;
    case 101: return kVK_F9;
    case 109: return kVK_F10;
    case 103: return kVK_F11;
    case 111: return kVK_F12;
    case 114: return kVK_INSERT;
    case 115: return kVK_HOME;
    case 117: return kVK_DELETE;
    case 116: return kVK_PRIOR;
    case 118: return kVK_F4;
    case 119: return kVK_END;
    case 120: return kVK_F2;
    case 121: return kVK_NEXT;
    case 122: return kVK_F1;
    case 123: return kVK_LEFT;
    case 124: return kVK_RIGHT;
    case 125: return kVK_DOWN;
    case 126: return kVK_UP;
    case 0x69: return kVK_F13;
    case 0x6B: return kVK_F14;
    case 0x71: return kVK_F15;
    case 0x6A: return kVK_F16;
  }
  return kVK_NONE;
}

static int MacKeyEventToVK(NSEvent* pEvent, int& flag)
{
  int code = kVK_NONE;
  
  const NSInteger mod = [pEvent modifierFlags];
  
  if (mod & NSShiftKeyMask) flag |= kFSHIFT;
  if (mod & NSCommandKeyMask) flag |= kFCONTROL;
  if (mod & NSAlternateKeyMask) flag |= kFALT;
  if ((mod & NSControlKeyMask) /*&& !IsRightClickEmulateEnabled()*/) flag |= kFLWIN;

  int rawcode = [pEvent keyCode];
  
  code = MacKeyCodeToVK(rawcode);
  if (code == kVK_NONE)
  {
    NSString *str = NULL;
    
    if (!str || ![str length]) str = [pEvent charactersIgnoringModifiers];
    
    if (!str || ![str length])
    {
      if (!code)
      {
        code = 1024 + rawcode; // raw code
        flag |= kFVIRTKEY;
      }
    }
    else
    {
      code = [str characterAtIndex:0];
      if (code >= NSF1FunctionKey && code <= NSF24FunctionKey)
      {
        flag |= kFVIRTKEY;
        code += kVK_F1 - NSF1FunctionKey;
      }
      else
      {
        if (code >= 'a' && code <= 'z') code += 'A'-'a';
        if (code == 25 && (flag & kFSHIFT)) code = kVK_TAB;
        if (isalnum(code) || code==' ' || code == '\r' || code == '\n' || code ==27 || code == kVK_TAB) flag |= kFVIRTKEY;
      }
    }
  }
  else
  {
    flag |= kFVIRTKEY;
    if (code == 8) code = '\b';
  }
  
  if (!(flag & kFVIRTKEY)) flag &= ~kFSHIFT;
  
  return code;
}

#ifndef IGRAPHICS_MENU_RCVR
#warning The iPlug2 Obj-C namespace is not customized. Did you forget to include IPlugOBJCPrefix.pch?
#endif

@implementation IGRAPHICS_MENU_RCVR

- (NSMenuItem*) menuItem
{
  return nsMenuItem;
}

- (void) onMenuSelection:(id) sender
{
  nsMenuItem = sender;
}

@end

@implementation IGRAPHICS_MENU

- (id) initWithIPopupMenuAndReceiver: (IPopupMenu*) pMenu : (NSView*) pView
{
  [self initWithTitle: @""];

  NSMenuItem* nsMenuItem = nil;
  NSMutableString* nsMenuItemTitle = nil;

  [self setAutoenablesItems:NO];

  int numItems = pMenu->NItems();

  for (int i = 0; i < numItems; ++i)
  {
    IPopupMenu::Item* pMenuItem = pMenu->GetItem(i);

    nsMenuItemTitle = [[[NSMutableString alloc] initWithUTF8String:pMenuItem->GetText()] autorelease];

    if (pMenu->GetPrefix())
    {
      NSString* prefixString = 0;

      switch (pMenu->GetPrefix())
      {
        case 0: prefixString = [NSString stringWithUTF8String:""]; break;
        case 1: prefixString = [NSString stringWithFormat:@"%1d: ", i+1]; break;
        case 2: prefixString = [NSString stringWithFormat:@"%02d: ", i+1]; break;
        case 3: prefixString = [NSString stringWithFormat:@"%03d: ", i+1]; break;
      }

      [nsMenuItemTitle insertString:prefixString atIndex:0];
    }

    if (pMenuItem->GetIsSeparator())
    {
      [self addItem:[NSMenuItem separatorItem]];
    }
    else if (pMenuItem->GetSubmenu())
    {
      nsMenuItem = [self addItemWithTitle:nsMenuItemTitle action:nil keyEquivalent:@""];
      NSMenu* subMenu = [[IGRAPHICS_MENU alloc] initWithIPopupMenuAndReceiver:pMenuItem->GetSubmenu() :pView];
      [self setSubmenu: subMenu forItem:nsMenuItem];
      [subMenu release];
    }
    else
    {
      nsMenuItem = [self addItemWithTitle:nsMenuItemTitle action:@selector(onMenuSelection:) keyEquivalent:@""];
      
      [nsMenuItem setTarget:pView];
    }
    
    if (nsMenuItem && !pMenuItem->GetIsSeparator())
    {
      [nsMenuItem setIndentationLevel:pMenuItem->GetIsTitle() ? 1 : 0 ];
      [nsMenuItem setEnabled:pMenuItem->GetEnabled() ? YES : NO];
      [nsMenuItem setState:pMenuItem->GetChecked() ? NSOnState : NSOffState];
    }
  }

  mIPopupMenu = pMenu;

  return self;
}

- (IPopupMenu*) iPopupMenu
{
  return mIPopupMenu;
}

@end

@implementation IGRAPHICS_TEXTFIELD

- (bool) becomeFirstResponder;
{
  bool success = [super becomeFirstResponder];
  if (success)
  {
    NSTextView *textField = (NSTextView*) [self currentEditor];
    if( [textField respondsToSelector: @selector(setInsertionPointColor:)] )
      [textField setInsertionPointColor: [self textColor]];
  }
  return success;
}

@end

// IGRAPHICS_TEXTFIELDCELL based on...

// https://red-sweater.com/blog/148/what-a-difference-a-cell-makes

// This source code is provided to you compliments of Red Sweater Software under the license as described below. NOTE: This is the MIT License.
//
// Copyright (c) 2006 Red Sweater Software
//
// Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

@implementation IGRAPHICS_TEXTFIELDCELL

- (NSRect) drawingRectForBounds: (NSRect) inRect
{
  // Get the parent's idea of where we should draw
  NSRect outRect = [super drawingRectForBounds:inRect];
  
  // When the text field is being
  // edited or selected, we have to turn off the magic because it screws up
  // the configuration of the field editor.  We sneak around this by
  // intercepting selectWithFrame and editWithFrame and sneaking a
  // reduced, centered rect in at the last minute.
  if (mIsEditingOrSelecting == NO)
  {
    // Get our ideal size for current text
    NSSize textSize = [self cellSize];
    
    // Center that in the proposed rect
    float heightDelta = outRect.size.height - textSize.height;
    
    outRect.size.height -= heightDelta;
    outRect.origin.y += (heightDelta / 2);
  }
  
  return outRect;
}

- (void) selectWithFrame: (NSRect) aRect inView: (NSView*) controlView editor: (NSText*) textObj delegate: (id) anObject start: (NSInteger) selStart length: (NSInteger) selLength
{
  aRect = [self drawingRectForBounds:aRect];
  mIsEditingOrSelecting = YES;
  [super selectWithFrame:aRect inView:controlView editor:textObj delegate:anObject start:selStart length:selLength];
  mIsEditingOrSelecting = NO;
}

- (void) editWithFrame: (NSRect) aRect inView: (NSView*) controlView editor: (NSText*) textObj delegate: (id) anObject event: (NSEvent*) theEvent
{
  aRect = [self drawingRectForBounds:aRect];
  mIsEditingOrSelecting = YES;
  [super editWithFrame:aRect inView:controlView editor:textObj delegate:anObject event:theEvent];
  mIsEditingOrSelecting = NO;
}
@end


@implementation IGRAPHICS_FORMATTER

- (void) dealloc
{
  [filterCharacterSet release];
  [super dealloc];
}

- (BOOL) isPartialStringValid:(NSString*) partialString newEditingString:(NSString**) newString errorDescription:(NSString**) error
{
  if (filterCharacterSet != nil)
  {
    int i = 0;
    int len = (int) [partialString length];

    for (i = 0; i < len; i++)
    {
      if (![filterCharacterSet characterIsMember:[partialString characterAtIndex:i]])
      {
        return NO;
      }
    }
  }

  if (maxLength)
  {
    if ([partialString length] > maxLength)
    {
      return NO;
    }
  }

  if (maxValue && [partialString intValue] > maxValue)
  {
    return NO;
  }

  return YES;
}

- (void) setAcceptableCharacterSet: (NSCharacterSet*) inCharacterSet
{
  [inCharacterSet retain];
  [filterCharacterSet release];
  filterCharacterSet = inCharacterSet;
}

- (void) setMaximumLength: (int) inLength
{
  maxLength = inLength;
}

- (void) setMaximumValue: (int) inValue
{
  maxValue = inValue;
}

- (NSString*) stringForObjectValue: (id) anObject
{
  if ([anObject isKindOfClass:[NSString class]])
  {
    return anObject;
  }

  return nil;
}

- (BOOL) getObjectValue: (id*) anObject forString:(NSString*) string errorDescription: (NSString **) error
{
  if (anObject && string)
  {
    *anObject = [NSString stringWithString:string];
  }

  return YES;
}
@end

#pragma mark -

extern StaticStorage<CoreTextFontDescriptor> sFontDescriptorCache;

#ifdef IGRAPHICS_ACCESSKIT
IGraphicsAccessibilityMac::IGraphicsAccessibilityMac(IGraphics& graphics, NSView* pView)
: IGraphicsAccessibility(graphics)
{
  mAdapter = accesskit_macos_adapter_new((void*) pView, false, ActionHandler, this);
}

IGraphicsAccessibilityMac::~IGraphicsAccessibilityMac()
{
  accesskit_macos_adapter_free(mAdapter);
}

void IGraphicsAccessibilityMac::UpdateIfActive(accesskit_tree_update_factory factory, void* pUserData)
{
  if (accesskit_macos_queued_events* pEvents = accesskit_macos_adapter_update_if_active(mAdapter, factory, pUserData))
    accesskit_macos_queued_events_raise(pEvents);
}

void IGraphicsAccessibilityMac::SetViewFocused(bool focused)
{
  if (focused == mViewFocused)
    return;

  mViewFocused = focused;

  if (accesskit_macos_queued_events* pEvents = accesskit_macos_adapter_update_view_focus_state(mAdapter, focused))
    accesskit_macos_queued_events_raise(pEvents);
}

NSArray* IGraphicsAccessibilityMac::GetChildren()
{
  return (NSArray*) accesskit_macos_adapter_view_children(mAdapter, ActivationHandler, this);
}

id IGraphicsAccessibilityMac::GetFocus()
{
  return (id) accesskit_macos_adapter_focus(mAdapter, ActivationHandler, this);
}

id IGraphicsAccessibilityMac::HitTest(NSPoint point)
{
  return (id) accesskit_macos_adapter_hit_test(mAdapter, point.x, point.y, ActivationHandler, this);
}
#endif

@implementation IGRAPHICS_VIEW

- (CALayer *)makeBackingLayer
{
  // CAMetalLayer is correct for both Metal and GLES - ANGLE uses Metal backend on macOS
  // NB: this file is not ARC; the caller retains, so the layer must be autoreleased
  // or it is stranded (with its drawable pool) every time the window closes
#if defined IGRAPHICS_METAL || defined IGRAPHICS_GLES2 || defined IGRAPHICS_GLES3
  return [[[CAMetalLayer alloc] init] autorelease];
#else
  return [[[CALayer alloc] init] autorelease];
#endif
}

- (id) initWithIGraphics: (IGraphicsMac*) pGraphics
{
  TRACE

  mGraphics = pGraphics;
  NSRect r = NSMakeRect(0.f, 0.f, (float) pGraphics->WindowWidth(), (float) pGraphics->WindowHeight());
  self = [super initWithFrame:r];
  
  mMouseOutDuringDrag = false;
  mScaleResizeDrag = false;
  mTooltipPanel = nil;
  mTooltipLabel = nil;
  mTooltipShowTimer = nil;
  mTooltipHideTimer = nil;
  mTooltipControl = nullptr;
  mTooltipAnchorPoint = NSZeroPoint;

  self.layer.frame = r;
  self.wantsLayer = YES;
  self.layer.opaque = YES;
  self.layerContentsRedrawPolicy = NSViewLayerContentsRedrawDuringViewResize;
  [self registerForDraggedTypes:@[NSPasteboardTypeFileURL, NSFilenamesPboardType]];
  
  #if defined IGRAPHICS_METAL || defined IGRAPHICS_GLES2 || defined IGRAPHICS_GLES3
  CAMetalLayer* mtlLayer = (CAMetalLayer*) self.layer;
  [mtlLayer setPixelFormat:MTLPixelFormatBGRA8Unorm];
  mtlLayer.device = [MTLCreateSystemDefaultDevice() autorelease]; // Create-rule +1, property assignment retains
  mtlLayer.framebufferOnly = YES;
  #elif defined IGRAPHICS_GL2 || defined IGRAPHICS_GL3
  NSOpenGLPixelFormatAttribute profile = NSOpenGLProfileVersionLegacy;
  #if defined IGRAPHICS_GL3
    profile = (NSOpenGLPixelFormatAttribute)NSOpenGLProfileVersion3_2Core;
  #endif
  const NSOpenGLPixelFormatAttribute attrs[] =  {
    NSOpenGLPFAAccelerated,
    NSOpenGLPFANoRecovery,
    NSOpenGLPFADoubleBuffer,
    NSOpenGLPFAAlphaSize, 8,
    NSOpenGLPFAColorSize, 24,
    NSOpenGLPFADepthSize, 0,
    NSOpenGLPFAStencilSize, 8,
    NSOpenGLPFAOpenGLProfile, profile,
    (NSOpenGLPixelFormatAttribute) 0
  };
  NSOpenGLPixelFormat* pPixelFormat = [[NSOpenGLPixelFormat alloc] initWithAttributes:attrs];
  NSOpenGLContext* pGLContext = [[NSOpenGLContext alloc] initWithFormat:pPixelFormat shareContext:nil];
  
  #ifdef DEBUG
  // CGLEnable([context CGLContextObj], kCGLCECrashOnRemovedFunctions); //SKIA_GL2 will crash
  #endif

  self.pixelFormat = pPixelFormat;
  self.openGLContext = pGLContext;
  self.wantsBestResolutionOpenGLSurface = YES;
  #endif // IGRAPHICS_GL2 || defined IGRAPHICS_GL3
  
  #if defined IGRAPHICS_GLES2 || defined IGRAPHICS_GLES3
  EGLDisplay display = eglGetPlatformDisplay(EGLenum(EGL_PLATFORM_ANGLE_ANGLE), 0, 0);
  
  if (!display) {
    DBGMSG("eglGetPlatformDisplay() returned error %i", eglGetError());
  }
  
  if (eglInitialize(display, nil, nil) == 0) {
    DBGMSG("eglInitialize() returned error %i", eglGetError());
  }
  
  const EGLint configAttribs[9] = {
    EGL_BLUE_SIZE, 8,
    EGL_GREEN_SIZE, 8,
    EGL_RED_SIZE, 8,
    EGL_DEPTH_SIZE, 24,
    EGL_NONE};
  EGLint numConfigs = 0;
  EGLConfig configs[1];
  
  if (eglChooseConfig(display, configAttribs, configs, 1, &numConfigs) == 0) {
    DBGMSG("eglChooseConfig() returned error %i", eglGetError());
  }
  
  if (!configs[0]) {
    DBGMSG("Empty config returned in eglChooseConfig()");
  }
  
  #if defined IGRAPHICS_GLES2
  const EGLint contextAttribs [5] = {
    EGL_CONTEXT_MAJOR_VERSION, 2,
    EGL_CONTEXT_MINOR_VERSION, 0,
    EGL_NONE,
  };
  #elif defined IGRAPHICS_GLES3
  const EGLint contextAttribs [5] = {
    EGL_CONTEXT_MAJOR_VERSION, 3,
    EGL_CONTEXT_MINOR_VERSION, 0,
    EGL_NONE,
  };
  #endif
  
  EGLContext context = eglCreateContext(display, configs[0], nullptr, contextAttribs);
  
  if (!context) {
    DBGMSG("eglCreateContext() returned error %d", eglGetError());
  }
  
  EGLSurface surface = eglCreateWindowSurface(display, configs[0], (__bridge EGLNativeWindowType) [self layer], nullptr);
  
  if (!surface) {
    DBGMSG("eglCreateWindowSurface() returned error %d", eglGetError());
  }

  mEGLSurface = surface;
  mEGLDisplay = display;
  mEGLContext = context;
  #endif


  #if !defined IGRAPHICS_GL2 && !defined IGRAPHICS_GL3
  [self setTimer];
  #endif
  
  return self;
}

#if defined IGRAPHICS_GL2 || defined IGRAPHICS_GL3
- (void) prepareOpenGL
{
  [super prepareOpenGL];
  
  [self activateGLContext];
  
  // Synchronize buffer swaps with vertical refresh rate
  GLint swapInt = 1;
  [[self openGLContext] setValues:&swapInt forParameter:NSOpenGLCPSwapInterval];
  
  [self setTimer];
}
#endif

static CVReturn displayLinkCallback(CVDisplayLinkRef displayLink, const CVTimeStamp* now, const CVTimeStamp* outputTime, CVOptionFlags flagsIn, CVOptionFlags* flagsOut, void* displayLinkContext)
{
  dispatch_source_t source = (dispatch_source_t) displayLinkContext;
  dispatch_source_merge_data(source, 1);
  
  return kCVReturnSuccess;
}

- (void) onTimer: (NSTimer*) pTimer
{
  [self render];
}

- (void) setTimer
{
  [self killTimer];

  if (!mGraphics)
    return;

#ifdef IGRAPHICS_CVDISPLAYLINK
  __block IGRAPHICS_VIEW* weakSelf = self;
  mDisplaySource = dispatch_source_create(DISPATCH_SOURCE_TYPE_DATA_ADD, 0, 0, dispatch_get_main_queue());
  dispatch_source_set_event_handler(mDisplaySource, ^(){
    [weakSelf render];
  });
  dispatch_resume(mDisplaySource);

  CVReturn cvReturn;

  cvReturn = CVDisplayLinkCreateWithActiveCGDisplays(&mDisplayLink);
  
  assert(cvReturn == kCVReturnSuccess);

  cvReturn = CVDisplayLinkSetOutputCallback(mDisplayLink, &displayLinkCallback, (void*) mDisplaySource);
  assert(cvReturn == kCVReturnSuccess);

  #if defined IGRAPHICS_GL2 || defined IGRAPHICS_GL3
  CGLContextObj cglContext = [[self openGLContext] CGLContextObj];
  CGLPixelFormatObj cglPixelFormat = [[self pixelFormat] CGLPixelFormatObj];
  CVDisplayLinkSetCurrentCGDisplayFromOpenGLContext(mDisplayLink, cglContext, cglPixelFormat);
  #endif
  
  CGDirectDisplayID viewDisplayID =
      (CGDirectDisplayID) [self.window.screen.deviceDescription[@"NSScreenNumber"] unsignedIntegerValue];;

  cvReturn = CVDisplayLinkSetCurrentCGDisplay(mDisplayLink, viewDisplayID);

  assert(cvReturn == kCVReturnSuccess);
  
  CVDisplayLinkStart(mDisplayLink);
#else
  const int fps = mGraphics->FPS();
  double sec = 1.0 / (double) (fps > 0 ? fps : 60);
  mTimer = [NSTimer timerWithTimeInterval:sec target:self selector:@selector(onTimer:) userInfo:nil repeats:YES];
  [[NSRunLoop currentRunLoop] addTimer: mTimer forMode: (NSString*) kCFRunLoopCommonModes];
#endif
}

- (void) detachGraphics
{
  if (mTextFieldView)
    [self endUserInput];

  if (mOwnsColorPanelTarget && [NSColorPanel sharedColorPanelExists])
  {
    NSColorPanel* colorPanel = [NSColorPanel sharedColorPanel];
    [colorPanel setTarget:nil];
    [colorPanel setAction:NULL];
  }
  mOwnsColorPanelTarget = false;

  mColorPickerFunc = nullptr;
  [self killTimer];
  [[NSNotificationCenter defaultCenter] removeObserver:self];
  mGraphics = nullptr;
}

- (void) killTimer
{
  [self resetTooltipState];
#ifdef IGRAPHICS_CVDISPLAYLINK
  if (mDisplayLink)
  {
    CVDisplayLinkStop(mDisplayLink);
    CVDisplayLinkRelease(mDisplayLink);
    mDisplayLink = nil;
  }
  if (mDisplaySource)
  {
    dispatch_source_cancel(mDisplaySource);
    dispatch_release(mDisplaySource);
    mDisplaySource = nil;
  }
#else
  if (mTimer)
  {
    [mTimer invalidate];
    mTimer = nullptr;
  }
#endif
}

- (void) dealloc
{
  if ([NSColorPanel sharedColorPanelExists])
  {
    NSColorPanel* colorPanel = [NSColorPanel sharedColorPanel];
    if (mOwnsColorPanelTarget)
    {
      [colorPanel setTarget:nil];
      [colorPanel setAction:NULL];
      mOwnsColorPanelTarget = false;
    }
    [colorPanel close];
  }

  if (mTextFieldView)
  {
    [mTextFieldView setDelegate:nil];
    [mTextFieldView removeFromSuperview];
    [mTextFieldView release];
    mTextFieldView = nullptr;
  }

  [self killTimer];
  [mTooltipPanel release];
  mTooltipPanel = nil;
  [mTooltipLabel release];
  mTooltipLabel = nil;
  mColorPickerFunc = nullptr;
  [mMoveCursor release];
  [mTrackingArea release];
  [[NSNotificationCenter defaultCenter] removeObserver:self];
  [super dealloc];
}


- (BOOL) isOpaque
{
  return mGraphics ? YES : NO;
}

- (BOOL) isFlipped
{
  return YES;
}

- (void) viewDidChangeEffectiveAppearance
{
  if (!mGraphics)
    return;

  if (@available(macOS 10.14, *)) {
    BOOL isDarkMode = [[[self effectiveAppearance] name] isEqualToString: (NSAppearanceNameDarkAqua)];
    mGraphics->OnAppearanceChanged(isDarkMode ? EUIAppearance::Dark : EUIAppearance::Light);
  }
}

- (BOOL) acceptsFirstResponder
{
  return YES;
}

#ifdef IGRAPHICS_ACCESSKIT
- (void) updateAccessibilityFocus
{
  if (mAccessibility)
  {
    NSWindow* pWindow = [self window];
    mAccessibility->SetViewFocused(pWindow && [pWindow isKeyWindow] && [pWindow firstResponder] == self);
  }
}

- (BOOL) becomeFirstResponder
{
  BOOL result = [super becomeFirstResponder];

  // The window's first responder hasn't been updated yet
  dispatch_async(dispatch_get_main_queue(), ^{ [self updateAccessibilityFocus]; });

  return result;
}

- (BOOL) resignFirstResponder
{
  BOOL result = [super resignFirstResponder];
  dispatch_async(dispatch_get_main_queue(), ^{ [self updateAccessibilityFocus]; });
  return result;
}

- (void) windowKeyStateChanged: (NSNotification*) pNotification
{
  [self updateAccessibilityFocus];
}

- (NSArray*) accessibilityChildren
{
  NSArray* pChildren = [super accessibilityChildren];

  if (mAccessibility)
  {
    NSArray* pControlChildren = mAccessibility->GetChildren();

    // Any subviews (e.g. a text entry) come after the controls
    if (pControlChildren)
      pChildren = pChildren ? [pControlChildren arrayByAddingObjectsFromArray: pChildren] : pControlChildren;
  }

  return pChildren;
}

- (id) accessibilityFocusedUIElement
{
  if (mAccessibility && [[self window] firstResponder] == self)
  {
    id pElement = mAccessibility->GetFocus();

    if (pElement)
      return pElement;
  }

  return [super accessibilityFocusedUIElement];
}

- (id) accessibilityHitTest: (NSPoint) point
{
  // Subviews take priority, since they are on top of the controls
  for (NSView* pSubview in [self subviews])
  {
    if (![pSubview isHidden] && NSPointInRect([self convertPoint: [[self window] convertPointFromScreen: point] fromView: nil], [pSubview frame]))
      return [super accessibilityHitTest: point];
  }

  if (mAccessibility)
  {
    id pElement = mAccessibility->HitTest(point);

    if (pElement)
      return pElement;
  }

  return [super accessibilityHitTest: point];
}
#endif

- (BOOL) acceptsFirstMouse: (NSEvent*) pEvent
{
  return YES;
}

- (void) viewWillMoveToWindow: (NSWindow*) newWindow
{
  if (!newWindow)
  {
    [self resetTooltipState];
  }
  [super viewWillMoveToWindow:newWindow];
}

- (void) viewDidMoveToWindow
{
  NSWindow* pWindow = [self window];

#ifdef IGRAPHICS_ACCESSKIT
  [[NSNotificationCenter defaultCenter] removeObserver:self name:NSWindowDidBecomeKeyNotification object:nil];
  [[NSNotificationCenter defaultCenter] removeObserver:self name:NSWindowDidResignKeyNotification object:nil];

  if (pWindow)
  {
    [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(windowKeyStateChanged:) name:NSWindowDidBecomeKeyNotification object:pWindow];
    [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(windowKeyStateChanged:) name:NSWindowDidResignKeyNotification object:pWindow];
  }

  dispatch_async(dispatch_get_main_queue(), ^{ [self updateAccessibilityFocus]; });
#endif
  
  if (pWindow)
  {
    [pWindow makeFirstResponder: self];
    [pWindow setAcceptsMouseMovedEvents: YES];
    
    CGFloat newScale = [pWindow backingScaleFactor];

    if (mGraphics)
      mGraphics->SetScreenScale(newScale);
    
    #if defined IGRAPHICS_METAL || defined IGRAPHICS_GLES2 || defined IGRAPHICS_GLES3
    [[NSNotificationCenter defaultCenter] addObserver:self
                                             selector:@selector(frameDidChange:)
                                                 name:NSViewFrameDidChangeNotification
                                               object:self];
    #endif
    
    #if defined IGRAPHICS_GL2 || defined IGRAPHICS_GL3
    [[NSNotificationCenter defaultCenter] addObserver:self
                                             selector:@selector(frameDidChange:)
                                                 name:NSViewGlobalFrameDidChangeNotification
                                               object:self];
    #endif
    
//    [[NSNotificationCenter defaultCenter] addObserver:self
//                                             selector:@selector(windowResized:) name:NSWindowDidEndLiveResizeNotification
//                                               object:pWindow];
//
//    [[NSNotificationCenter defaultCenter] addObserver:self
//                                             selector:@selector(windowFullscreened:) name:NSWindowDidEnterFullScreenNotification
//                                               object:pWindow];
//
//    [[NSNotificationCenter defaultCenter] addObserver:self
//                                             selector:@selector(windowFullscreened:) name:NSWindowDidExitFullScreenNotification
//                                               object:pWindow];
  }
}

- (void) viewDidChangeBackingProperties:(NSNotification*) pNotification
{
  NSWindow* pWindow = [self window];
  
  if (!pWindow || !mGraphics)
    return;
  
  CGFloat newScale = [pWindow backingScaleFactor];
  
  mGraphics->SetPlatformContext(nullptr);
  
  if (newScale != mGraphics->GetScreenScale())
    mGraphics->SetScreenScale(newScale);

  self.layer.contentsScale = [[self window] backingScaleFactor];

#if defined IGRAPHICS_GL2 || defined IGRAPHICS_GL3
  self.layer.contentsScale = 1./newScale;
#elif defined IGRAPHICS_METAL || defined IGRAPHICS_GLES2 || defined IGRAPHICS_GLES3
  [(CAMetalLayer*)[self layer] setDrawableSize:CGSizeMake(self.frame.size.width * newScale,
                                                          self.frame.size.height * newScale)];
#endif
}

- (CGContextRef) getCGContextRef
{
  CGContextRef pCGC = [NSGraphicsContext currentContext].CGContext;
  return [NSGraphicsContext graphicsContextWithCGContext: pCGC flipped: YES].CGContext;
}

// not called for layer backed views
- (void) drawRect: (NSRect) bounds
{
  #if defined IGRAPHICS_CPU
  if (mGraphics)
  {
    mGraphics->SetPlatformContext([self getCGContextRef]);
      
    if (mGraphics->GetPlatformContext())
    {
      const NSRect *rects;
      NSInteger numRects;
      [self getRectsBeingDrawn:&rects count:&numRects];
      IRECTList drawRects;

      for (int i = 0; i < numRects; i++)
        drawRects.Add(ToIRECT(mGraphics, &rects[i]));
      
      mGraphics->Draw(drawRects);
    }
  }
  #endif
}

- (void) render
{
  if (!mGraphics)
    return;

  mDirtyRects.Clear();
  
  if (mGraphics->IsDirty(mDirtyRects))
  {
    mGraphics->SetAllControlsClean();
      
    #if defined IGRAPHICS_CPU
      for (int i = 0; i < mDirtyRects.Size(); i++)
        [self setNeedsDisplayInRect:ToNSRect(mGraphics, mDirtyRects.Get(i))];
    #else
    IGraphics::ScopedGLContext scopedGLCtx {mGraphics};
      // so just draw on each frame, if something is dirty
    mGraphics->Draw(mDirtyRects);
    [self swapBuffers]; // No-op for Metal
    #endif
  }
}

- (void) getMouseXY: (NSEvent*) pEvent : (float&) x : (float&) y
{
  if (mGraphics)
  {
    NSPoint pt = [self convertPoint:[pEvent locationInWindow] fromView:nil];
    x = pt.x / mGraphics->GetDrawScale();
    y = pt.y / mGraphics->GetDrawScale();
   
    mGraphics->DoCursorLock(x, y, mPrevX, mPrevY);
    mGraphics->SetTabletInput(pEvent.subtype == NSTabletPointEventSubtype);
  }
}

- (IMouseInfo) getMouseLeft: (NSEvent*) pEvent
{
  IMouseInfo info;
  [self getMouseXY:pEvent : info.x : info.y];
  int mods = (int) [pEvent modifierFlags];
  info.ms = IMouseMod(true, (mods & NSCommandKeyMask), (mods & NSShiftKeyMask), (mods & NSControlKeyMask), (mods & NSAlternateKeyMask));

  return info;
}

- (IMouseInfo) getMouseRight: (NSEvent*) pEvent
{
  IMouseInfo info;
  [self getMouseXY:pEvent : info.x : info.y];
  int mods = (int) [pEvent modifierFlags];
  info.ms = IMouseMod(false, true, (mods & NSShiftKeyMask), (mods & NSControlKeyMask), (mods & NSAlternateKeyMask));

  return info;
}

- (void) updateTrackingAreas
{
  [super updateTrackingAreas]; // This is needed to get mouseEntered and mouseExited
    
  if (mTrackingArea != nil)
  {
    [self removeTrackingArea:mTrackingArea];
    [mTrackingArea release];
  }
    
  int opts = (NSTrackingMouseEnteredAndExited | NSTrackingMouseMoved | NSTrackingActiveAlways | NSTrackingEnabledDuringMouseDrag);
  mTrackingArea = [ [NSTrackingArea alloc] initWithRect:[self bounds] options:opts owner:self userInfo:nil];
  [self addTrackingArea:mTrackingArea];
}

- (void) mouseEntered: (NSEvent*) pEvent
{
  mMouseOutDuringDrag = false;
  
  if (mGraphics)
  {
    mGraphics->OnSetCursor();
  }
}

- (void) mouseExited: (NSEvent*) pEvent
{
  [self resetTooltipState];
  if (mGraphics)
  {
    if (!mGraphics->ControlIsCaptured())
    {
      mGraphics->OnMouseOut();
    }
    else
    {
      mMouseOutDuringDrag = true;
    }
  }
}

- (void) mouseDown: (NSEvent*) pEvent
{
  [self resetTooltipState];
  IMouseInfo info = [self getMouseLeft:pEvent];
  if (mGraphics)
  {
    if (([pEvent clickCount] - 1) % 2)
    {
      mGraphics->OnMouseDblClick(info.x, info.y, info.ms);
    }
    else
    {
      std::vector<IMouseInfo> list {info};
      mGraphics->OnMouseDown(list);

      // Hosts may resize the embedded parent asynchronously, and resizing a
      // top-anchored macOS window also moves its bottom-left origin. Keep the
      // drag anchor in screen coordinates so neither movement feeds back into
      // the scale calculation.
      if (mGraphics->GetResizingInProcess())
      {
        mScaleResizeDrag = true;
        mScaleResizeScreenStart = [[self window] convertPointToScreen:[pEvent locationInWindow]];
        mScaleResizeLocalStartX = info.x;
        mScaleResizeLocalStartY = info.y;
        mScaleResizeStartDrawScale = mGraphics->GetDrawScale();
      }
    }
  }
}

- (void) mouseUp: (NSEvent*) pEvent
{
  IMouseInfo info = [self getMouseLeft:pEvent];
  if (mGraphics)
  {
    std::vector<IMouseInfo> list {info};
    mGraphics->OnMouseUp(list);
    mScaleResizeDrag = false;

    if (mMouseOutDuringDrag)
    {
      mGraphics->OnMouseOut();
      mMouseOutDuringDrag = false;
    }
  }
}

- (void) mouseDragged: (NSEvent*) pEvent
{
  // Cache previous values before retrieving the new mouse position (which will update them)
  float prevX = mPrevX;
  float prevY = mPrevY;
  IMouseInfo info = [self getMouseLeft:pEvent];
  if (mGraphics && mScaleResizeDrag && mGraphics->GetResizingInProcess())
  {
    const NSPoint screenPoint = [[self window] convertPointToScreen:[pEvent locationInWindow]];
    const float drawScale = mGraphics->GetDrawScale();
    const float physicalX = (mScaleResizeLocalStartX * mScaleResizeStartDrawScale)
                          + static_cast<float>(screenPoint.x - mScaleResizeScreenStart.x);
    const float physicalY = (mScaleResizeLocalStartY * mScaleResizeStartDrawScale)
                          - static_cast<float>(screenPoint.y - mScaleResizeScreenStart.y);
    info.x = physicalX / drawScale;
    info.y = physicalY / drawScale;
  }
  if (mGraphics && !mGraphics->IsInPlatformTextEntry())
  {
    info.dX = info.x - prevX;
    info.dY = info.y - prevY;
    std::vector<IMouseInfo> list {info};
    mGraphics->OnMouseDrag(list);
  }
}

- (void) rightMouseDown: (NSEvent*) pEvent
{
  [self resetTooltipState];
  IMouseInfo info = [self getMouseRight:pEvent];
  if (mGraphics)
  {
    if (([pEvent clickCount] - 1) % 2)
    {
      mGraphics->OnMouseDblClick(info.x, info.y, info.ms);
    }
    else
    {
      std::vector<IMouseInfo> list {info};
      mGraphics->OnMouseDown(list);
    }
  }
}

- (void) rightMouseUp: (NSEvent*) pEvent
{
  IMouseInfo info = [self getMouseRight:pEvent];
  if (mGraphics)
  {
    std::vector<IMouseInfo> list {info};
    mGraphics->OnMouseUp(list);
  }
}

- (void) rightMouseDragged: (NSEvent*) pEvent
{
  // Cache previous values before retrieving the new mouse position (which will update them)
  float prevX = mPrevX;
  float prevY = mPrevY;
  IMouseInfo info = [self getMouseRight:pEvent];

  if (mGraphics && !mTextFieldView)
  {
    info.dX = info.x - prevX;
    info.dY = info.y - prevY;
    std::vector<IMouseInfo> list {info};
    mGraphics->OnMouseDrag(list);
  }
}

- (void) mouseMoved: (NSEvent*) pEvent
{
  IMouseInfo info = [self getMouseLeft:pEvent];
  if (mGraphics)
  {
    mGraphics->OnMouseOver(info.x, info.y, info.ms);
    NSPoint viewPt = [self convertPoint:[pEvent locationInWindow] fromView:nil];
    [self updateTooltipHoverAtPoint:viewPt];
  }
}

- (void) keyDown: (NSEvent*) pEvent
{
  [self resetTooltipState];
  if (!mGraphics)
  {
    [[self nextResponder] keyDown:pEvent];
    return;
  }

  int flag = 0;
  int code = MacKeyEventToVK(pEvent, flag);
  NSString *s = [pEvent charactersIgnoringModifiers];

  unichar c = 0;
  
  if ([s length] == 1)
    c = [s characterAtIndex:0];
  
  if(!static_cast<bool>(flag & kFVIRTKEY))
  {
    code = kVK_NONE;
  }
  
  char utf8[5];
  WDL_MakeUTFChar(utf8, c, 4);
  
  IKeyPress keyPress {utf8, code, static_cast<bool>(flag & kFSHIFT),
                                  static_cast<bool>(flag & kFCONTROL),
                                  static_cast<bool>(flag & kFALT)};
  
  bool handle = mGraphics->OnKeyDown(mPrevX, mPrevY, keyPress);
  
  if (!handle)
  {
    [[self nextResponder] keyDown:pEvent];
  }
}

- (void) keyUp: (NSEvent*) pEvent
{
  if (!mGraphics)
  {
    [[self nextResponder] keyUp:pEvent];
    return;
  }

  int flag = 0;
  int code = MacKeyEventToVK(pEvent, flag);
  NSString *s = [pEvent charactersIgnoringModifiers];
  
  unichar c = 0;
  
  if ([s length] == 1)
    c = [s characterAtIndex:0];
  
  if(!static_cast<bool>(flag & kFVIRTKEY))
  {
    code = kVK_NONE;
  }
  
  char utf8[5];
  WDL_MakeUTFChar(utf8, c, 4);
  
  IKeyPress keyPress {utf8, code, static_cast<bool>(flag & kFSHIFT),
                                  static_cast<bool>(flag & kFCONTROL),
                                  static_cast<bool>(flag & kFALT)};
  
  bool handle = mGraphics->OnKeyUp(mPrevX, mPrevY, keyPress);
  
  if (!handle)
  {
    [[self nextResponder] keyUp:pEvent];
  }
}

- (void) scrollWheel: (NSEvent*) pEvent
{
  [self resetTooltipState];
  if (mTextFieldView) [self endUserInput ];
  IMouseInfo info = [self getMouseLeft:pEvent];
  float d = [pEvent deltaY];
  if (mGraphics)
    mGraphics->OnMouseWheel(info.x, info.y, info.ms, d);
}

static void MakeCursorFromName(NSCursor*& cursor, const char *name)
{
  // get paths and intialise images etc.
  const char* basePath = "/System/Library/Frameworks/ApplicationServices.framework/Versions/A/Frameworks/HIServices.framework/Versions/A/Resources/cursors/";
  
  NSString* imagePath = [NSString stringWithFormat:@"%s%s/cursor.pdf", basePath, name];
  NSString* infoPath = [NSString stringWithFormat:@"file:%s%s/info.plist", basePath, name];
  NSImage* fileImage = [[NSImage alloc] initByReferencingFile: imagePath];
  NSDictionary* info = [NSDictionary dictionaryWithContentsOfURL:[NSURL URLWithString:infoPath]];
  if (!fileImage || !info || [fileImage size].width <= 0.0 || [fileImage size].height <= 0.0)
  {
    [fileImage release];
    return;
  }

  NSImage *cursorImage = [[NSImage alloc] initWithSize:[fileImage size]];
  
  // get info from dictionary
  double hotX = [info[@"hotx-scaled"] doubleValue];
  double hotY = [info[@"hoty-scaled"] doubleValue];
  double blur = [info[@"blur"] doubleValue];
  double offsetX = [info[@"shadowoffsetx"] doubleValue];
  double offsetY = [info[@"shadowoffsety"] doubleValue];
  NSArray* shadowColorArr = [info[@"shadowcolor"] isKindOfClass:[NSArray class]] ? info[@"shadowcolor"] : nil;
  double red = [shadowColorArr count] > 0 ? [shadowColorArr[0] doubleValue] : 0.0;
  double green = [shadowColorArr count] > 1 ? [shadowColorArr[1] doubleValue] : 0.0;
  double blue = [shadowColorArr count] > 2 ? [shadowColorArr[2] doubleValue] : 0.0;
  double alpha = [shadowColorArr count] > 3 ? [shadowColorArr[3] doubleValue] : 0.0;
  CGColorRef shadowColor = CGColorCreateGenericRGB(red, green, blue, alpha);
  
  for (int scale = 1; scale <= 4; scale++)
  {
    // scale
    NSAffineTransform* xform = [NSAffineTransform transform];
    [xform scaleBy:scale];
    id hints = @{ NSImageHintCTM: xform };
    CGImageRef rasterCGImage = [fileImage CGImageForProposedRect:NULL context:nil hints:hints];
    if (!rasterCGImage)
      continue;
    
    // apply shadow
    size_t width = CGImageGetWidth(rasterCGImage);
    size_t height = CGImageGetHeight(rasterCGImage);
    if (width == 0 || height == 0)
      continue;

    CGSize offset = CGSize { static_cast<CGFloat>(offsetX * scale), static_cast<CGFloat>(offsetY * scale) };
    CGContextRef shadowContext = CGBitmapContextCreate(NULL, width, height, CGImageGetBitsPerComponent(rasterCGImage), 0, CGImageGetColorSpace(rasterCGImage), CGImageGetBitmapInfo(rasterCGImage));
    if (!shadowContext)
      continue;

    CGContextSetShadowWithColor(shadowContext, offset, blur * scale, shadowColor);
    CGContextDrawImage(shadowContext, CGRectMake(0, 0, width, height), rasterCGImage);
    CGImageRef shadowCGImage = CGBitmapContextCreateImage(shadowContext);
    if (shadowCGImage)
    {
      // add to cursor image
      NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithCGImage:shadowCGImage];
      [rep setSize:[fileImage size]];
      [cursorImage addRepresentation:rep];
      [rep release];
      CGImageRelease(shadowCGImage);
    }
    
    // release
    CGContextRelease(shadowContext);
  }
  
  // create cursor
  if ([[cursorImage representations] count] > 0)
    cursor = [[NSCursor alloc] initWithImage:cursorImage hotSpot:NSMakePoint(hotX, hotY)];
  
  // release
  [cursorImage release];
  [fileImage release];
  CGColorRelease(shadowColor);
}

- (void) setMouseCursor: (ECursor) cursorType
{
  NSCursor* pCursor = nullptr;
  
  bool helpCurrent = false;
  bool helpRequested = false;
    
  switch (cursorType)
  {
    case ECursor::ARROW: pCursor = [NSCursor arrowCursor]; break;
    case ECursor::IBEAM: pCursor = [NSCursor IBeamCursor]; break;
    case ECursor::WAIT:
      if ([NSCursor respondsToSelector:@selector(busyButClickableCursor)])
        pCursor = [NSCursor performSelector:@selector(busyButClickableCursor)];
      break;
    case ECursor::CROSS: pCursor = [NSCursor crosshairCursor]; break;
    case ECursor::UPARROW:
      if ([NSCursor respondsToSelector:@selector(_windowResizeNorthCursor)])
          pCursor = [NSCursor performSelector:@selector(_windowResizeNorthCursor)];
      else
          pCursor = [NSCursor resizeUpCursor];
      break;
    case ECursor::SIZENWSE:
      if ([NSCursor respondsToSelector:@selector(_windowResizeNorthWestSouthEastCursor)])
        pCursor = [NSCursor performSelector:@selector(_windowResizeNorthWestSouthEastCursor)];
      break;
    case ECursor::SIZENESW:
      if ([NSCursor respondsToSelector:@selector(_windowResizeNorthEastSouthWestCursor)])
        pCursor = [NSCursor performSelector:@selector(_windowResizeNorthEastSouthWestCursor)];
      break;
    case ECursor::SIZEWE:
      if ([NSCursor respondsToSelector:@selector(_windowResizeEastWestCursor)])
        pCursor = [NSCursor performSelector:@selector(_windowResizeEastWestCursor)];
      else
        pCursor = [NSCursor resizeLeftRightCursor];
      break;
    case ECursor::SIZENS:
      if ([NSCursor respondsToSelector:@selector(_windowResizeNorthSouthCursor)])
        pCursor = [NSCursor performSelector:@selector(_windowResizeNorthSouthCursor)];
      else
        pCursor = [NSCursor resizeUpDownCursor];
      break;
    case ECursor::SIZEALL:
    {
      if (!mMoveCursor)
        MakeCursorFromName(mMoveCursor, "move");
      pCursor = mMoveCursor;
      break;
    }
    case ECursor::INO: pCursor = [NSCursor operationNotAllowedCursor]; break;
    case ECursor::HAND: pCursor = [NSCursor pointingHandCursor]; break;
    case ECursor::APPSTARTING:
      if ([NSCursor respondsToSelector:@selector(busyButClickableCursor)])
        pCursor = [NSCursor performSelector:@selector(busyButClickableCursor)];
       break;
    case ECursor::HELP:
      if ([NSCursor respondsToSelector:@selector(_helpCursor)])
        pCursor = [NSCursor performSelector:@selector(_helpCursor)];
      helpRequested = true;
      break;
    default: pCursor = [NSCursor arrowCursor]; break;
  }

  if ([NSCursor respondsToSelector:@selector(helpCursorShown)])
    helpCurrent = [NSCursor performSelector:@selector(helpCursorShown)];
    
  if (helpCurrent && !helpRequested)
  {
    // N.B. - suppress warnings for this call only
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wobjc-method-access"
    [NSCursor _setHelpCursor : false];
#pragma clang diagnostic pop
  }
    
  if (!pCursor)
    pCursor = [NSCursor arrowCursor];

  [pCursor set];
}

- (void) removeFromSuperview
{
  [[self retain] autorelease];

  if (mTextFieldView)
    [self endUserInput];
  
  if (mGraphics)
  {
    IGraphicsMac* pGraphics = mGraphics;
    mGraphics = nullptr;
    pGraphics->SetPlatformContext(nullptr);
    
    //For some APIs (AUv2) this is where we know about the window being closed, close via delegate
    pGraphics->GetDelegate()->CloseWindow();
  }
  [super removeFromSuperview];
}

- (void) controlTextDidEndEditing: (NSNotification*) aNotification
{
  if (!mGraphics || !mTextFieldView)
  {
    [self endUserInput];
    return;
  }

  const char* txt = [[mTextFieldView stringValue] UTF8String];

  mGraphics->SetControlValueAfterTextEdit(txt ? txt : "");
  mGraphics->SetAllControlsDirty();

  [self endUserInput ];
}

// Escape cancels text entry (as on Windows) instead of committing it.
- (BOOL) control: (NSControl*) control textView: (NSTextView*) textView doCommandBySelector: (SEL) commandSelector
{
  if (commandSelector == @selector(cancelOperation:))
  {
    [self endUserInput ];
    if (mGraphics)
      mGraphics->SetAllControlsDirty();
    return YES;
  }
  return NO;
}

- (IPopupMenu*) createPopupMenu: (IPopupMenu&) menu : (NSRect) bounds;
{
  IGRAPHICS_MENU_RCVR* pDummyView = [[[IGRAPHICS_MENU_RCVR alloc] initWithFrame:bounds] autorelease];
  NSMenu* pNSMenu = [[[IGRAPHICS_MENU alloc] initWithIPopupMenuAndReceiver:&menu : pDummyView] autorelease];
  NSPoint wp = {bounds.origin.x, bounds.origin.y + bounds.size.height + 4};

  NSMenuItem* pSelectedItem = nil;
  
  auto selectedItemIdx = menu.GetChosenItemIdx();

  if (selectedItemIdx >= 0 && selectedItemIdx < [pNSMenu numberOfItems])
  {
    pSelectedItem = [pNSMenu itemAtIndex:selectedItemIdx];
  }
  
  if (pSelectedItem != nil)
  {
    wp = {bounds.origin.x, bounds.origin.y};
  }
  
  [pNSMenu popUpMenuPositioningItem:pSelectedItem atLocation:wp inView:self];
  
  NSMenuItem* pChosenItem = [pDummyView menuItem];
  NSMenu* pChosenMenu = [pChosenItem menu];
  IPopupMenu* pIPopupMenu = [(IGRAPHICS_MENU*) pChosenMenu iPopupMenu];

  long chosenItemIdx = [pChosenMenu indexOfItem: pChosenItem];

  if (chosenItemIdx > -1 && pIPopupMenu)
  {
    pIPopupMenu->SetChosenItemIdx((int) chosenItemIdx);
    return pIPopupMenu;
  }
  else
    return nullptr;
}

- (void) createTextEntry: (int) paramIdx : (const IText&) text : (const char*) str : (int) length : (NSRect) areaRect;
{
  if (!mGraphics || mTextFieldView)
    return;

  mTextFieldView = [[IGRAPHICS_TEXTFIELD alloc] initWithFrame: areaRect];
  
  if (text.mVAlign == EVAlign::Middle)
  {
    IGRAPHICS_TEXTFIELDCELL* pCell = [[IGRAPHICS_TEXTFIELDCELL alloc] initTextCell:@"textfield"];
    [mTextFieldView setCell: pCell];
    [pCell release];
    [mTextFieldView setEditable: TRUE];
    [mTextFieldView setDrawsBackground: TRUE];
  }

  CoreTextFontDescriptor* CTFontDescriptor = CoreTextHelpers::GetCTFontDescriptor(text, sFontDescriptorCache);
  if (CTFontDescriptor)
  {
    double ratio = CTFontDescriptor->GetEMRatio() * mGraphics->GetDrawScale();
    NSFontDescriptor* fontDescriptor = (NSFontDescriptor*) CTFontDescriptor->GetDescriptor();
    NSFont* font = [NSFont fontWithDescriptor: fontDescriptor size: text.mSize * ratio];
    [mTextFieldView setFont: font];
  }
  
  switch (text.mAlign)
  {
    case EAlign::Near:
      [mTextFieldView setAlignment: NSLeftTextAlignment];
      break;
    case EAlign::Center:
      [mTextFieldView setAlignment: NSCenterTextAlignment];
      break;
    case EAlign::Far:
      [mTextFieldView setAlignment: NSRightTextAlignment];
      break;
    default:
      break;
  }

  const IParam* pParam = paramIdx > kNoParameter ? mGraphics->GetDelegate()->GetParam(paramIdx) : nullptr;

  // set up formatter
  if (pParam)
  {
    NSMutableCharacterSet *characterSet = [[NSMutableCharacterSet alloc] init];

    switch ( pParam->Type() )
    {
      case IParam::kTypeEnum:
      case IParam::kTypeInt:
      case IParam::kTypeBool:
        [characterSet addCharactersInString:@"0123456789-+"];
        break;
      case IParam::kTypeDouble:
        [characterSet addCharactersInString:@"0123456789.-+"];
        break;
      default:
        break;
    }

    [mTextFieldView setFormatter:[[[IGRAPHICS_FORMATTER alloc] init] autorelease]];
    [[mTextFieldView formatter] setAcceptableCharacterSet:characterSet];
    [[mTextFieldView formatter] setMaximumLength:length];
    [characterSet release];
  }

  [[mTextFieldView cell] setLineBreakMode: NSLineBreakByTruncatingTail];
  [mTextFieldView setAllowsEditingTextAttributes:NO];
  [mTextFieldView setTextColor:ToNSColor(text.mTextEntryFGColor)];
  [mTextFieldView setBackgroundColor:ToNSColor(text.mTextEntryBGColor)];

  NSString* pInitialStr = str ? [NSString stringWithUTF8String:str] : @"";
  [mTextFieldView setStringValue: pInitialStr ? pInitialStr : @""];

#ifndef COCOA_TEXTENTRY_BORDERED
  [mTextFieldView setBordered: NO];
  [mTextFieldView setFocusRingType:NSFocusRingTypeNone];
#endif

  [mTextFieldView setDelegate: self];

  [self addSubview: mTextFieldView];
  NSWindow* pWindow = [self window];
  [pWindow makeKeyAndOrderFront:nil];
  [pWindow makeFirstResponder: mTextFieldView];
}

- (void) endUserInput
{
  if (mTextFieldView)
  {
    [mTextFieldView setDelegate: nil];
    [mTextFieldView removeFromSuperview];
    [mTextFieldView release];
    mTextFieldView = nullptr;
  }

  NSWindow* pWindow = [self window];
  if (pWindow)
    [pWindow makeFirstResponder: self];

  if (mGraphics)
    mGraphics->ClearInTextEntryControl();
}

- (BOOL) promptForColor: (IColor&) color : (IColorPickerHandlerFunc) func;
{
  NSColorPanel* colorPanel = [NSColorPanel sharedColorPanel];
  mColorPickerFunc = func;
  mOwnsColorPanelTarget = (colorPanel != nil);

  [colorPanel setTarget:self];
  [colorPanel setShowsAlpha: TRUE];
  [colorPanel setAction:@selector(onColorPicked:)];
  [colorPanel setColor:ToNSColor(color)];
  [colorPanel orderFront:nil];

  return colorPanel != nil;
}

- (void) onColorPicked: (NSColorPanel*) pColorPanel
{
  if (mGraphics && mColorPickerFunc)
    mColorPickerFunc(FromNSColor([pColorPanel color]));
}

static const NSTimeInterval kStwTooltipHoverDelay = 0.6;
static const NSTimeInterval kStwTooltipAutoHideDelay = 20.0;
static const CGFloat kStwTooltipMaxWidth = 280.0;

- (void) cancelTooltipTimers
{
  if (mTooltipShowTimer)
  {
    [mTooltipShowTimer invalidate];
    mTooltipShowTimer = nil;
  }
  if (mTooltipHideTimer)
  {
    [mTooltipHideTimer invalidate];
    mTooltipHideTimer = nil;
  }
}

- (void) hideTooltip
{
  [self cancelTooltipTimers];
  if (mTooltipPanel)
  {
    [mTooltipPanel orderOut:nil];
  }
}

- (void) resetTooltipState
{
  [self hideTooltip];
  mTooltipControl = nullptr;
}

- (void) ensureTooltipPanel
{
  if (mTooltipPanel)
    return;

  NSRect initialRect = NSMakeRect(0.0, 0.0, 120.0, 24.0);
  mTooltipPanel = [[NSPanel alloc] initWithContentRect:initialRect
                                             styleMask:(NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel)
                                               backing:NSBackingStoreBuffered
                                                 defer:YES];
  [mTooltipPanel setLevel:NSPopUpMenuWindowLevel];
  [mTooltipPanel setOpaque:NO];
  [mTooltipPanel setBackgroundColor:[NSColor clearColor]];
  [mTooltipPanel setHasShadow:YES];
  [mTooltipPanel setIgnoresMouseEvents:YES];
  [mTooltipPanel setHidesOnDeactivate:YES];
  [mTooltipPanel setReleasedWhenClosed:NO];
  [mTooltipPanel setCollectionBehavior:(NSWindowCollectionBehaviorTransient | NSWindowCollectionBehaviorIgnoresCycle)];

  NSView* content = [[[NSView alloc] initWithFrame:initialRect] autorelease];
  [content setWantsLayer:YES];
  content.layer.cornerRadius = 5.0;
  content.layer.borderWidth = 0.75;
  [mTooltipPanel setContentView:content];

  mTooltipLabel = [[NSTextField alloc] initWithFrame:initialRect];
  [mTooltipLabel setEditable:NO];
  [mTooltipLabel setSelectable:NO];
  [mTooltipLabel setBezeled:NO];
  [mTooltipLabel setDrawsBackground:NO];
  [mTooltipLabel setLineBreakMode:NSLineBreakByWordWrapping];
  [mTooltipLabel setUsesSingleLineMode:NO];
  [mTooltipLabel setPreferredMaxLayoutWidth:kStwTooltipMaxWidth];
  [mTooltipLabel setFont:[NSFont toolTipsFontOfSize:11.0]];
  [content addSubview:mTooltipLabel];
}

- (void) showTooltipText: (NSString*) text atViewPoint: (NSPoint) viewPoint
{
  if (!text || [text length] == 0 || !self.window || ![self.window isVisible])
    return;

  [self ensureTooltipPanel];

  if (@available(macOS 10.14, *))
  {
    // Dynamic NSColor.CGColor resolves against the thread's current drawing
    // appearance, not mTooltipPanel.appearance. In hosts whose window
    // appearance differs from the system/default appearance (e.g. dark Pro Tools
    // windows on light macOS), resolving bg.CGColor outside the view's
    // effectiveAppearance produces a light background with dark-mode white text.
    NSAppearance* appearance = [self effectiveAppearance] ?: [NSApp effectiveAppearance];
    [mTooltipPanel setAppearance:appearance];

    void (^applyColors)(void) = ^{
      NSColor* bg = [[NSColor windowBackgroundColor] colorWithAlphaComponent:0.96];
      NSColor* border = [[NSColor separatorColor] colorWithAlphaComponent:0.25];
      CGColorRef fgCG = [NSColor labelColor].CGColor;
      NSColor* fg = fgCG ? [NSColor colorWithCGColor:fgCG] : [NSColor labelColor];
      [mTooltipPanel.contentView.layer setBackgroundColor:bg.CGColor];
      [mTooltipPanel.contentView.layer setBorderColor:border.CGColor];
      [mTooltipLabel setTextColor:fg];
    };

    if (!appearance)
    {
      applyColors();
    }
    else if (@available(macOS 11.0, *))
    {
      [appearance performAsCurrentDrawingAppearance:applyColors];
    }
    else
    {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
      NSAppearance* prevAppearance = [[NSAppearance currentAppearance] retain];
      [NSAppearance setCurrentAppearance:appearance];
      applyColors();
      [NSAppearance setCurrentAppearance:prevAppearance];
      [prevAppearance release];
#pragma clang diagnostic pop
    }
  }
  else
  {
    [mTooltipPanel.contentView.layer setBackgroundColor:[[NSColor colorWithCalibratedWhite:0.15 alpha:0.96] CGColor]];
    [mTooltipPanel.contentView.layer setBorderColor:[[NSColor colorWithCalibratedWhite:0.4 alpha:0.9] CGColor]];
    [mTooltipLabel setTextColor:[NSColor whiteColor]];
  }

  [mTooltipLabel setStringValue:text];

  NSDictionary* attrs = [NSDictionary dictionaryWithObject:[mTooltipLabel font] forKey:NSFontAttributeName];
  NSRect textRect = [text boundingRectWithSize:NSMakeSize(kStwTooltipMaxWidth, 400.0)
                                       options:(NSStringDrawingUsesLineFragmentOrigin | NSStringDrawingUsesFontLeading)
                                    attributes:attrs];
  const CGFloat padX = 8.0;
  const CGFloat padY = 5.0;
  const CGFloat textW = ceil(NSWidth(textRect)) + 4.0;
  const CGFloat textH = ceil(NSHeight(textRect)) + 2.0;
  const CGFloat panelW = textW + padX * 2.0;
  const CGFloat panelH = textH + padY * 2.0;

  [mTooltipPanel.contentView setFrame:NSMakeRect(0.0, 0.0, panelW, panelH)];
  [mTooltipLabel setFrame:NSMakeRect(padX, padY, textW, textH)];

  NSPoint winPt = [self convertPoint:viewPoint toView:nil];
  NSRect screenAnchor = [self.window convertRectToScreen:NSMakeRect(winPt.x, winPt.y, 1.0, 1.0)];

  CGFloat originX = screenAnchor.origin.x + 12.0;
  CGFloat originY = screenAnchor.origin.y - panelH - 18.0;

  NSScreen* screen = self.window.screen ?: [NSScreen mainScreen];
  if (screen)
  {
    NSRect visible = [screen visibleFrame];
    if (originX + panelW > NSMaxX(visible) - 4.0)
      originX = NSMaxX(visible) - panelW - 4.0;
    if (originX < NSMinX(visible) + 4.0)
      originX = NSMinX(visible) + 4.0;
    if (originY < NSMinY(visible) + 4.0)
      originY = screenAnchor.origin.y + 18.0;
    if (originY + panelH > NSMaxY(visible) - 4.0)
      originY = NSMaxY(visible) - panelH - 4.0;
  }

  [mTooltipPanel setFrame:NSMakeRect(round(originX), round(originY), panelW, panelH) display:YES];
  [mTooltipPanel orderFront:nil];
}

- (void) onTooltipShowTimer: (NSTimer*) pTimer
{
  mTooltipShowTimer = nil;

  if (!mGraphics || !mGraphics->TooltipsEnabled() || mGraphics->ControlIsCaptured() || !self.window || ![self.window isVisible])
  {
    [self resetTooltipState];
    return;
  }

  IControl* current = mGraphics->GetMouseOverControl();
  if (!current || current != mTooltipControl || current->IsHidden())
  {
    [self resetTooltipState];
    return;
  }

  const char* tip = current->GetTooltip();
  if (!CStringHasContents(tip))
  {
    [self resetTooltipState];
    return;
  }

  [self showTooltipText:[NSString stringWithUTF8String:tip] atViewPoint:mTooltipAnchorPoint];

  if (mTooltipHideTimer)
  {
    [mTooltipHideTimer invalidate];
    mTooltipHideTimer = nil;
  }
  mTooltipHideTimer = [NSTimer timerWithTimeInterval:kStwTooltipAutoHideDelay
                                              target:self
                                            selector:@selector(onTooltipHideTimer:)
                                            userInfo:nil
                                             repeats:NO];
  [[NSRunLoop currentRunLoop] addTimer:mTooltipHideTimer forMode:(NSString*) kCFRunLoopCommonModes];
}

- (void) onTooltipHideTimer: (NSTimer*) pTimer
{
  mTooltipHideTimer = nil;
  if (mTooltipPanel)
  {
    [mTooltipPanel orderOut:nil];
  }
}

- (void) updateTooltipHoverAtPoint: (NSPoint) viewPoint
{
  if (!mGraphics || !mGraphics->TooltipsEnabled() || mGraphics->ControlIsCaptured())
  {
    [self resetTooltipState];
    return;
  }

  IControl* hovered = mGraphics->GetMouseOverControl();
  if (hovered && (hovered->IsHidden() || !CStringHasContents(hovered->GetTooltip())))
    hovered = nullptr;

  if (hovered != mTooltipControl)
  {
    [self hideTooltip];
    mTooltipControl = hovered;
    mTooltipAnchorPoint = viewPoint;
    if (mTooltipControl)
    {
      mTooltipShowTimer = [NSTimer timerWithTimeInterval:kStwTooltipHoverDelay
                                                  target:self
                                                selector:@selector(onTooltipShowTimer:)
                                                userInfo:nil
                                                 repeats:NO];
      [[NSRunLoop currentRunLoop] addTimer:mTooltipShowTimer forMode:(NSString*) kCFRunLoopCommonModes];
    }
  }
  else if (mTooltipControl)
  {
    mTooltipAnchorPoint = viewPoint;
    if (mTooltipPanel && [mTooltipPanel isVisible])
    {
      const char* tip = mTooltipControl->GetTooltip();
      if (CStringHasContents(tip))
      {
        NSString* nextText = [NSString stringWithUTF8String:tip];
        if (![nextText isEqualToString:[mTooltipLabel stringValue]])
          [self showTooltipText:nextText atViewPoint:mTooltipAnchorPoint];
      }
      else
      {
        [self resetTooltipState];
      }
    }
  }
}

- (NSString*) view: (NSView*) pView stringForToolTip: (NSToolTipTag) tag point: (NSPoint) point userData: (void*) pData
{
  (void) pView;
  (void) tag;
  (void) point;
  (void) pData;
  return @"";
}

- (void) registerToolTip: (IRECT&) bounds owner: (IControl*) pControl
{
  (void) bounds;
  (void) pControl;
}

static BOOL CanReadDraggedFileURLs(NSPasteboard* pPasteBoard)
{
  if (!pPasteBoard)
    return NO;

  if ([pPasteBoard canReadObjectForClasses:@[[NSURL class]]
                                   options:@{NSPasteboardURLReadingFileURLsOnlyKey: @YES}])
    return YES;

  return [[pPasteBoard types] containsObject:NSFilenamesPboardType];
}

- (NSDragOperation) draggingEntered: (id<NSDraggingInfo>) sender
{
  return CanReadDraggedFileURLs([sender draggingPasteboard])
    ? NSDragOperationGeneric
    : NSDragOperationNone;
}

- (NSDragOperation) draggingUpdated: (id<NSDraggingInfo>) sender
{
  return [self draggingEntered:sender];
}

- (BOOL) prepareForDragOperation: (id<NSDraggingInfo>) sender
{
  return CanReadDraggedFileURLs([sender draggingPasteboard]);
}

- (BOOL) performDragOperation: (id<NSDraggingInfo>) sender
{
  if (!mGraphics)
    return NO;

  NSPasteboard* pPasteBoard = [sender draggingPasteboard];
  std::vector<std::string> ownedPaths;

  NSArray* pURLs = [pPasteBoard readObjectsForClasses:@[[NSURL class]]
                                              options:@{NSPasteboardURLReadingFileURLsOnlyKey: @YES}];
  for (id obj in pURLs)
  {
    if ([obj isKindOfClass:[NSURL class]])
    {
      NSURL* pURL = (NSURL*) obj;
      NSURL* pFilePathURL = [pURL filePathURL] ?: pURL;
      NSString* pPath = [pFilePathURL path];
      if ([pPath length] > 0)
      {
        const char* fsPath = [pPath fileSystemRepresentation];
        if (fsPath && fsPath[0] != '\0')
          ownedPaths.emplace_back(fsPath);
      }
    }
  }

  if (ownedPaths.empty() && [[pPasteBoard types] containsObject:NSFilenamesPboardType])
  {
    id propList = [pPasteBoard propertyListForType:NSFilenamesPboardType];
    if ([propList isKindOfClass:[NSArray class]])
    {
      for (id obj in (NSArray*) propList)
      {
        if ([obj isKindOfClass:[NSString class]])
        {
          const char* path = [(NSString*) obj fileSystemRepresentation];
          if (path && path[0] != '\0')
            ownedPaths.emplace_back(path);
        }
      }
    }
  }

  if (ownedPaths.empty())
    return NO;

  NSPoint point = [sender draggingLocation];
  NSPoint relativePoint = [self convertPoint: point fromView:nil];

  const float scale = mGraphics->GetDrawScale();
  if (scale <= 0.f)
    return NO;

  const float x = relativePoint.x / scale;
  const float y = relativePoint.y / scale;
  if (ownedPaths.size() == 1)
  {
    mGraphics->OnDrop(ownedPaths[0].c_str(), x, y);
  }
  else
  {
    std::vector<const char*> paths;
    paths.reserve(ownedPaths.size());
    for (const auto& path : ownedPaths)
      paths.push_back(path.c_str());
    mGraphics->OnDropMultiple(paths, x, y);
  }
  return YES;
}

- (NSDragOperation)draggingSession:(NSDraggingSession*) session sourceOperationMaskForDraggingContext:(NSDraggingContext)context
{
  return NSDragOperationCopy;
}

#if defined IGRAPHICS_METAL || defined IGRAPHICS_GLES2 || defined IGRAPHICS_GLES3
- (void) frameDidChange:(NSNotification*) pNotification
{
  NSWindow* pWindow = [self window];
  CGFloat scale = pWindow ? [pWindow backingScaleFactor] : [[NSScreen mainScreen] backingScaleFactor];
  if (scale <= 0.0)
    scale = 1.0;

  [(CAMetalLayer*)[self layer] setDrawableSize:CGSizeMake(self.frame.size.width * scale,
                                                          self.frame.size.height * scale)];
}
#endif
#if defined IGRAPHICS_GL2 || defined IGRAPHICS_GL3
- (void) frameDidChange:(NSNotification*) pNotification
{
  [self activateGLContext];
}
#endif

//- (void) windowResized: (NSNotification*) notification;
//{
//  if(!mGraphics)
//    return;
//
//  NSSize windowSize = [[self window] frame].size;
//  NSRect viewFrameInWindowCoords = [self convertRect: [self bounds] toView: nil];
//
//  float width = windowSize.width - viewFrameInWindowCoords.origin.x;
//  float height = windowSize.height - viewFrameInWindowCoords.origin.y;
//
//  float scaleX = width / mGraphics->Width();
//  float scaleY = height / mGraphics->Height();
//
//  if(mGraphics->GetUIResizerMode() == EUIResizerMode::Scale)
//    mGraphics->Resize(width, height, mGraphics->GetDrawScale());
//  else // EUIResizerMode::Size
//    mGraphics->Resize(mGraphics->Width(), mGraphics->Height(), Clip(std::min(scaleX, scaleY), 0.1f, 10.f));
//}
//
//- (void) windowFullscreened: (NSNotification*) pNotification;
//{
//  NSSize windowSize = [[self window] frame].size;
//  NSRect viewFrameInWindowCoords = [self convertRect: [self bounds] toView: nil];
//
//  float width = windowSize.width - viewFrameInWindowCoords.origin.x;
//  float height = windowSize.height - viewFrameInWindowCoords.origin.y;
//
//  float scaleX = width / mGraphics->Width();
//  float scaleY = height / mGraphics->Height();
//
//  if(mGraphics->GetUIResizerMode() == EUIResizerMode::Scale)
//    mGraphics->Resize(width, height, mGraphics->GetDrawScale());
//  else // EUIResizerMode::Size
//    mGraphics->Resize(mGraphics->Width(), mGraphics->Height(), Clip(std::min(scaleX, scaleY), 0.1f, 10.f));
//}

- (void) activateGLContext
{
#if defined IGRAPHICS_GL2 || defined IGRAPHICS_GL3
  [[self openGLContext] makeCurrentContext];
#endif

#if defined IGRAPHICS_GLES2 || defined IGRAPHICS_GLES3
  if (mEGLDisplay != EGL_NO_DISPLAY && mEGLContext != EGL_NO_CONTEXT)
    eglMakeCurrent(mEGLDisplay, mEGLSurface, mEGLSurface, mEGLContext);
#endif
}

- (void) deactivateGLContext
{
#if defined IGRAPHICS_GL2 || defined IGRAPHICS_GL3
  [NSOpenGLContext clearCurrentContext];
#endif

#if defined IGRAPHICS_GLES2 || defined IGRAPHICS_GLES3
  if (mEGLDisplay != EGL_NO_DISPLAY)
    eglMakeCurrent(mEGLDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
#endif
}

- (void) swapBuffers
{
#if defined IGRAPHICS_GL2 || defined IGRAPHICS_GL3
  [[self openGLContext] flushBuffer];
#endif

#if defined IGRAPHICS_GLES2 || defined IGRAPHICS_GLES3
  if (mEGLDisplay != EGL_NO_DISPLAY && mEGLSurface != EGL_NO_SURFACE)
    eglSwapBuffers(mEGLDisplay, mEGLSurface);
#endif
}

#if defined IGRAPHICS_GLES2 || defined IGRAPHICS_GLES3
- (EGLDisplay) getEGLDisplay
{
  return mEGLDisplay;
}

- (EGLSurface) getEGLSurface
{
  return mEGLSurface;
}

- (EGLContext) getEGLContext
{
  return mEGLContext;
}
#endif

@end
