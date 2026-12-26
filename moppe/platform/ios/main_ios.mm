// iOS platform layer: UIKit + MTKView with two floating analog controls.
// Landscape on phones; the iPad window can rotate and resize.
//
//   lower-left half                  walk + strafe on foot; steer +
//                                    throttle/brake/reverse riding
//   right half                       drag to look around
//   buttons                          the HUD's current actions

#include <moppe/nhal/metal/metal_device.hh>
#include <moppe/platform/input.hh>
#include <moppe/renderer/nhal_renderer.hh>

#include <algorithm>
#include <cmath>

#import <MetalKit/MetalKit.h>
#import <UIKit/UIKit.h>

using moppe::platform::Config;
using moppe::platform::ControlState;
using moppe::platform::Game;
using moppe::platform::Key;
using moppe::platform::Offer;

static Game* g_game = 0;
static Config g_config;
static UIWindow* g_window = nil;

static float
control_axis (CGFloat displacement, CGFloat dead_zone, CGFloat travel) {
  const CGFloat magnitude = std::abs (displacement);
  if (magnitude <= dead_zone)
    return 0;
  const float value =
    (float)std::min (1.0, (magnitude - dead_zone) / (travel - dead_zone));
  return displacement < 0 ? -value : value;
}

// ------------------------------------------------------------------

@interface MoppeTouchView : MTKView
- (void)showOffers:(const std::vector<Offer>&)offers;
@end

@implementation MoppeTouchView {
  NSMutableDictionary<NSNumber*, UIButton*>* m_buttons;
  std::vector<Offer> m_offers;
  UITouch* m_pointer_touch;
  UITouch* m_drive_touch;
  UITouch* m_look_touch;
  CGPoint m_drive_center;
  CGPoint m_look_last;
  float m_steer;
  float m_drive;
  CAShapeLayer* m_drive_base;
  CAShapeLayer* m_drive_knob;
}

- (CAShapeLayer*)controlLayerWithRadius:(CGFloat)radius
                                  color:(UIColor*)color
                                   fill:(CGFloat)fill {
  CAShapeLayer* layer = [CAShapeLayer layer];
  layer.bounds = CGRectMake (0, 0, radius * 2, radius * 2);
  layer.path = [UIBezierPath bezierPathWithOvalInRect:layer.bounds].CGPath;
  layer.fillColor = [color colorWithAlphaComponent:fill].CGColor;
  layer.strokeColor = [color colorWithAlphaComponent:0.5].CGColor;
  layer.lineWidth = 1.5;
  layer.hidden = YES;
  layer.zPosition = 100;
  layer.contentsScale = self.traitCollection.displayScale;
  [self.layer addSublayer:layer];
  return layer;
}

- (instancetype)initWithFrame:(CGRect)frame {
  self = [super initWithFrame:frame device:MTLCreateSystemDefaultDevice ()];
  if (self) {
    self.multipleTouchEnabled = YES;
    self.autoResizeDrawable = NO;
    self.drawableSize = self.bounds.size;
    UIColor* drive = [UIColor colorWithRed:0.72 green:0.86 blue:1.0 alpha:1.0];
    m_drive_base = [self controlLayerWithRadius:62 color:drive fill:0.08];
    m_drive_knob = [self controlLayerWithRadius:22 color:drive fill:0.28];
    m_buttons = [NSMutableDictionary dictionary];
  }
  return self;
}

- (BOOL)normalizedPoint:(CGPoint)p x:(CGFloat*)x y:(CGFloat*)y {
  const UIEdgeInsets si = self.safeAreaInsets;
  const CGFloat w = self.bounds.size.width - si.left - si.right;
  const CGFloat h = self.bounds.size.height - si.top - si.bottom;
  if (w <= 0 || h <= 0)
    return NO;
  *x = (p.x - si.left) / w;
  *y = (p.y - si.top) / h;
  return *x >= 0 && *x <= 1 && *y >= 0 && *y <= 1;
}

- (void)press:(UIButton*)button {
  button.selected = YES;
  g_game->key (Key (button.tag), true);
}

- (void)releaseButton:(UIButton*)button {
  if (button.selected) {
    button.selected = NO;
    g_game->key (Key (button.tag), false);
  }
}

- (void)showOffers:(const std::vector<Offer>&)offers {
  if (std::ranges::equal (
        offers, m_offers, [] (const Offer& a, const Offer& b) {
          return a.key == b.key && a.action == b.action;
        }))
    return;
  m_offers = offers;
  auto buttons = offers;
  // Keep jump/boost anchored under the thumb as nearby actions change.
  if (auto thumb = std::ranges::find (buttons, Key::Space, &Offer::key);
      thumb != buttons.end ())
    std::rotate (buttons.begin (), thumb, thumb + 1);
  if (std::ranges::any_of (offers,
                           [] (const Offer& offer) {
                             return offer.key == Key::C || offer.key == Key::Q;
                           }) &&
      std::ranges::find (offers, Key::Tab, &Offer::key) == offers.end ())
    buttons.push_back ({ Key::Tab, "View" });
  // A held button survives a label change. Release it if the action goes
  // away before UIKit gets the finger-up event.
  for (NSNumber* code in m_buttons.allKeys) {
    if (std::ranges::none_of (buttons, [code] (const Offer& offer) {
          return int (offer.key) == code.intValue;
        })) {
      [self releaseButton:m_buttons[code]];
      [m_buttons[code] removeFromSuperview];
      [m_buttons removeObjectForKey:code];
    }
  }
  for (const Offer& offer : buttons) {
    NSNumber* code = @(int (offer.key));
    UIButton* button = m_buttons[code];
    if (!button) {
      UIButtonConfiguration* style =
        [UIButtonConfiguration filledButtonConfiguration];
      style.cornerStyle = UIButtonConfigurationCornerStyleCapsule;
      style.baseForegroundColor = UIColor.whiteColor;
      style.baseBackgroundColor = [UIColor colorWithWhite:0.08 alpha:0.72];
      button = [UIButton buttonWithConfiguration:style primaryAction:nil];
      button.tag = int (offer.key);
      button.titleLabel.adjustsFontSizeToFitWidth = YES;
      [button addTarget:self
                  action:@selector (press:)
        forControlEvents:UIControlEventTouchDown];
      [button addTarget:self
                  action:@selector (releaseButton:)
        forControlEvents:UIControlEventTouchUpInside |
                         UIControlEventTouchUpOutside |
                         UIControlEventTouchCancel];
      m_buttons[code] = button;
      [self addSubview:button];
    }
    [self bringSubviewToFront:button];
    [button setTitle:[NSString stringWithUTF8String:offer.action.c_str ()]
            forState:UIControlStateNormal];
  }
  [self setNeedsLayout];
}

- (void)layoutSubviews {
  [super layoutSubviews];
  if (!CGSizeEqualToSize (self.drawableSize, self.bounds.size))
    self.drawableSize = self.bounds.size;
  const CGRect area =
    CGRectInset (self.safeAreaLayoutGuide.layoutFrame, 14, 12);
  const CGFloat gap = 8, height = 44;
  CGFloat right = CGRectGetMaxX (area), bottom = CGRectGetMaxY (area);
  CGFloat topRight = right, top = area.origin.y, column = 0;
  for (UIView* child in self.subviews) {
    if (![child isKindOfClass:UIButton.class])
      continue;
    UIButton* button = (UIButton*)child;
    const Key key = Key (button.tag);
    const CGFloat width =
      std::clamp (button.intrinsicContentSize.width, 76., 210.);
    if (key == Key::C || key == Key::Cheat || key == Key::Escape ||
        key == Key::Q || key == Key::Tab) {
      if (topRight - width < area.origin.x) {
        top += height + gap;
        topRight = CGRectGetMaxX (area);
      }
      topRight -= width;
      button.frame = CGRectMake (topRight, top, width, height);
      topRight -= gap;
    } else {
      if (bottom - height < top + height + gap) {
        right -= column + gap;
        column = 0;
        bottom = CGRectGetMaxY (area);
      }
      column = std::max (column, width);
      bottom -= height;
      button.frame = CGRectMake (right - width, bottom, width, height);
      bottom -= gap;
    }
  }
}

- (void)sendControls {
  if (!g_game)
    return;
  ControlState state;
  state.steer = m_steer * moppe::control_signal[mp_units::one];
  state.drive = m_drive * moppe::control_signal[mp_units::one];
  g_game->controls (state);
}

- (void)showBase:(CAShapeLayer*)base
            knob:(CAShapeLayer*)knob
          center:(CGPoint)center {
  base.position = center;
  knob.position = center;
  base.hidden = NO;
  knob.hidden = NO;
}

- (void)updateDrive:(CGPoint)p {
  const CGFloat travel = 62, dead_zone = 7;
  const CGFloat dx = p.x - m_drive_center.x;
  const CGFloat dy = m_drive_center.y - p.y;
  const float raw_steer = control_axis (dx, dead_zone, travel);
  const float magnitude = std::abs (raw_steer);
  m_steer =
    (raw_steer < 0 ? -1.0f : 1.0f) * magnitude * (0.35f + 0.65f * magnitude);
  m_drive = control_axis (dy, dead_zone, travel);

  const CGFloat length = std::sqrt (dx * dx + dy * dy);
  const CGFloat scale = length > travel ? travel / length : 1;
  m_drive_knob.position =
    CGPointMake (m_drive_center.x + dx * scale, m_drive_center.y - dy * scale);
}

- (void)touchesBegan:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  for (UITouch* t in touches) {
    const CGPoint p = [t locationInView:self];
    if (g_game->touch_mode () != Game::TouchMode::direct) {
      if (!m_pointer_touch)
        m_pointer_touch = t;
      continue;
    }

    CGFloat x, y;
    if (![self normalizedPoint:p x:&x y:&y] || y < 0.22)
      continue;

    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    if (x < 0.5 && !m_drive_touch) {
      m_drive_touch = t;
      m_drive_center = p;
      [self showBase:m_drive_base knob:m_drive_knob center:p];
      [self updateDrive:p];
    } else if (x >= 0.5 && !m_look_touch) {
      m_look_touch = t;
      m_look_last = p;
    }
    [CATransaction commit];
    [self sendControls];
  }
}

- (void)touchesMoved:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  bool changed = false;
  for (UITouch* t in touches) {
    if (t == m_drive_touch) {
      [self updateDrive:[t locationInView:self]];
      changed = true;
    } else if (t == m_look_touch && g_game) {
      // Dragging on the right turns the head, as the mouse does on a Mac.
      const CGPoint p = [t locationInView:self];
      using moppe::display_points;
      g_game->pointer_move (display_points (p.x),
                            display_points (p.y),
                            display_points (1.4f * (p.x - m_look_last.x)),
                            display_points (1.4f * (p.y - m_look_last.y)));
      m_look_last = p;
    }
  }
  [CATransaction commit];
  if (changed)
    [self sendControls];
}

- (void)endTouches:(NSSet<UITouch*>*)touches {
  bool changed = false;
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  for (UITouch* t in touches) {
    if (t == m_pointer_touch) {
      m_pointer_touch = nil;
      if (t.phase == UITouchPhaseEnded) {
        const CGPoint p = [t locationInView:self];
        for (bool down : { true, false })
          g_game->pointer_button (moppe::platform::PointerButton::Primary,
                                  down,
                                  moppe::display_points (p.x),
                                  moppe::display_points (p.y));
      }
    } else if (t == m_drive_touch) {
      m_drive_touch = nil;
      m_steer = m_drive = 0;
      m_drive_base.hidden = YES;
      m_drive_knob.hidden = YES;
      changed = true;
    } else if (t == m_look_touch) {
      m_look_touch = nil;
    }
  }
  [CATransaction commit];
  if (changed)
    [self sendControls];
}

- (void)touchesEnded:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  [self endTouches:touches];
}

// Interrupted touches must release every axis so driving cannot stick.
- (void)touchesCancelled:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  [self endTouches:touches];
}
@end

// ------------------------------------------------------------------

@interface MoppeViewController : UIViewController <MTKViewDelegate>
@property (nonatomic, assign) moppe::render::Renderer* renderer;
@end

@implementation MoppeViewController {
  double m_last_time;
}

- (BOOL)prefersHomeIndicatorAutoHidden {
  return YES;
}
- (BOOL)prefersStatusBarHidden {
  return YES;
}

- (void)drawInMTKView:(MTKView*)view {
  if (!g_game || !self.renderer)
    return;
  const double t = moppe::platform::now ()
                     .quantity_from (moppe::platform::host_clock_epoch)
                     .numerical_value_in (mp_units::si::second);
  float dt = m_last_time > 0 ? (float)(t - m_last_time) : 1.0f / 60;
  m_last_time = t;
  if (dt > 0.05f)
    dt = 0.05f;
  if (dt > 0)
    g_game->tick (moppe::seconds (dt));
  self.renderer->offer_platform_drawable ((__bridge void*)view.currentDrawable);
  g_game->render (*self.renderer);
}

- (void)mtkView:(MTKView*)view drawableSizeWillChange:(CGSize)size {
  if (!g_game)
    return;
  g_game->resize ((int)size.width, (int)size.height);
}
@end

// ------------------------------------------------------------------

@interface MoppeSceneDelegate : UIResponder <UIWindowSceneDelegate>
@property (strong, nonatomic) UIWindow* window;
@end

@implementation MoppeSceneDelegate

- (void)scene:(UIScene*)scene
  willConnectToSession:(UISceneSession*)session
               options:(UISceneConnectionOptions*)options {
  if (![scene isKindOfClass:[UIWindowScene class]])
    return;
  self.window = [[UIWindow alloc] initWithWindowScene:(UIWindowScene*)scene];
  g_window = self.window;

  MoppeViewController* vc = [[MoppeViewController alloc] init];
  MoppeTouchView* view =
    [[MoppeTouchView alloc] initWithFrame:self.window.bounds];
  if (![view.device supportsFamily:MTLGPUFamilyMetal4]) {
    UILabel* message = [[UILabel alloc] init];
    message.numberOfLines = 0;
    message.textAlignment = NSTextAlignmentCenter;
    message.backgroundColor = UIColor.systemBackgroundColor;
    message.text =
      @"Moppe needs Metal 4.\nTry an iPad or iPhone with an A14 or newer chip.";
    vc.view = message;
    self.window.rootViewController = vc;
    [self.window makeKeyAndVisible];
    return;
  }
  view.preferredFramesPerSecond = 30;
  view.colorPixelFormat = MTLPixelFormatBGRA8Unorm;
  view.depthStencilPixelFormat = MTLPixelFormatInvalid;
  view.sampleCount = 1;
  view.paused = YES;
  view.userInteractionEnabled = NO;
  vc.view = view;
  auto spinner = [[UIActivityIndicatorView alloc]
    initWithActivityIndicatorStyle:UIActivityIndicatorViewStyleLarge];
  spinner.center = view.center;
  spinner.autoresizingMask = UIViewAutoresizingFlexibleLeftMargin |
                             UIViewAutoresizingFlexibleRightMargin |
                             UIViewAutoresizingFlexibleTopMargin |
                             UIViewAutoresizingFlexibleBottomMargin;
  spinner.color = UIColor.whiteColor;
  view.backgroundColor = UIColor.blackColor;
  [view addSubview:spinner];
  [spinner startAnimating];
  self.window.rootViewController = vc;
  [self.window makeKeyAndVisible];

  // First-run shader compilation can outlast the scene creation watchdog.
  // Configure the layer on the main thread, then compile off it.
  __block auto device = moppe::nhal::create_metal_device (
    (CAMetalLayer*)view.layer, moppe::nhal::Format::bgra8_unorm);
  dispatch_async (dispatch_get_global_queue (QOS_CLASS_USER_INITIATED, 0), ^{
    __block auto renderer =
      moppe::nhal::create_renderer (std::move (device),
                                    moppe::nhal::world_shaders_metal (),
                                    1.0f,
                                    g_config.indirect);
    dispatch_async (dispatch_get_main_queue (), ^{
      if (g_window.rootViewController != vc)
        return;
      vc.renderer = renderer.release ();
      g_game->setup (*vc.renderer,
                     (int)view.drawableSize.width,
                     (int)view.drawableSize.height);
      [spinner removeFromSuperview];
      view.delegate = vc;
      view.userInteractionEnabled = YES;
      view.paused = NO;
    });
  });
}

- (void)sceneDidDisconnect:(UIScene*)scene {
  if (g_window == self.window)
    g_window = nil;
}
@end

// ------------------------------------------------------------------

@interface MoppeAppDelegate : UIResponder <UIApplicationDelegate>
@end

@implementation MoppeAppDelegate
- (UISceneConfiguration*)application:(UIApplication*)application
  configurationForConnectingSceneSession:(UISceneSession*)session
                                 options:(UISceneConnectionOptions*)options {
  UISceneConfiguration* configuration =
    [[UISceneConfiguration alloc] initWithName:@"Moppe"
                                   sessionRole:session.role];
  configuration.delegateClass = [MoppeSceneDelegate class];
  return configuration;
}
@end

// ------------------------------------------------------------------

namespace moppe {
  namespace platform {
    bool touch_controls () {
      return true;
    }

    bool offer_actions (const std::vector<Offer>& offers) {
      MoppeTouchView* view = (MoppeTouchView*)g_window.rootViewController.view;
      [view showOffers:offers];
      return true;
    }

    int run (Game& game, const Config& config) {
      g_game = &game;
      g_config = config;
      static char name[] = "moppe";
      static char* argv[] = { name, 0 };
      @autoreleasepool {
        return UIApplicationMain (
          1, argv, nil, NSStringFromClass ([MoppeAppDelegate class]));
      }
    }

    void request_quit () {
      // iOS apps don't exit programmatically.
    }

    void set_window_title (const std::string&) {}

    void set_pointer_captured (bool) {}

    void set_text_input (bool) {}

    Insets safe_insets () {
      Insets r;
      if (!g_window)
        return r;
      const UIEdgeInsets si = g_window.safeAreaInsets;
      r.left = display_points ((float)si.left);
      r.top = display_points ((float)si.top);
      r.right = display_points ((float)si.right);
      r.bottom = display_points ((float)si.bottom);
      return r;
    }
  }
}
