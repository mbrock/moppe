// UIKit + MTKView. Adventure gestures use the same pointer events as
// web/touch.js. Direct control (e.g. flight) keeps the stick and look zones.

#include <moppe/nhal/metal/metal_device.hh>
#include <moppe/platform/input.hh>
#include <moppe/renderer/nhal_renderer.hh>

#include <algorithm>
#include <cmath>
#include <optional>

#import <MetalKit/MetalKit.h>
#import <UIKit/UIKit.h>

using moppe::display_points;
using moppe::platform::Config;
using moppe::platform::ControlState;
using moppe::platform::Game;
using moppe::platform::Key;
using moppe::platform::Offer;
using moppe::platform::PointerButton;
using TouchMode = Game::TouchMode;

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
- (void)syncTouchMode;
@end

@implementation MoppeTouchView {
  NSMutableDictionary<NSNumber*, UIButton*>* m_buttons;
  std::vector<Offer> m_offers;
  UIButton* m_more;
  TouchMode m_mode;
  UITouch* m_pointer_touch;
  UITouch* m_second_touch;
  CGPoint m_last;
  CGFloat m_span;
  NSTimeInterval m_started;
  bool m_moved;
  std::optional<PointerButton> m_held;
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
    UIButtonConfiguration* style =
      [UIButtonConfiguration filledButtonConfiguration];
    style.image = [UIImage systemImageNamed:@"ellipsis"];
    style.cornerStyle = UIButtonConfigurationCornerStyleCapsule;
    style.baseBackgroundColor = [UIColor colorWithWhite:0.08 alpha:0.72];
    style.baseForegroundColor = UIColor.whiteColor;
    m_more = [UIButton buttonWithConfiguration:style primaryAction:nil];
    m_more.accessibilityLabel = @"More actions";
    m_more.hidden = YES;
    [m_more addTarget:self
                action:@selector (toggleActions)
      forControlEvents:UIControlEventTouchUpInside];
    [self addSubview:m_more];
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

- (void)toggleActions {
  m_more.selected = !m_more.selected;
  [self setNeedsLayout];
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
  m_more.hidden = m_mode != TouchMode::adventure;
  if (!m_more.hidden) {
    m_more.frame = CGRectMake (right - height, top, height, height);
    topRight -= height + gap;
  }
  for (UIView* child in self.subviews) {
    if (child == m_more || ![child isKindOfClass:UIButton.class])
      continue;
    UIButton* button = (UIButton*)child;
    const Key key = Key (button.tag);
    button.hidden = (m_mode == TouchMode::adventure && !m_more.selected) ||
                    (m_mode == TouchMode::chart && key != Key::Escape) ||
                    (m_mode == TouchMode::dialog && key != Key::Escape &&
                     key != Key::Tab && key != Key::C);
    if (button.hidden) {
      [self releaseButton:button];
      continue;
    }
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

- (void)pressPointer:(PointerButton)button {
  m_held = button;
  g_game->pointer_button (
    button, true, display_points (m_last.x), display_points (m_last.y));
}

- (void)releasePointer {
  if (m_held)
    g_game->pointer_button (
      *m_held, false, display_points (m_last.x), display_points (m_last.y));
  m_held.reset ();
  m_pointer_touch = m_second_touch = nil;
}

- (void)syncTouchMode {
  const auto mode = g_game->touch_mode ();
  if (mode == m_mode) {
    // Sample the hold on frames and before the first drag. A busy run loop
    // can deliver the drag before a delayed timer fires.
    if (mode == TouchMode::adventure && m_pointer_touch && !m_moved &&
        !m_held && CACurrentMediaTime () - m_started >= .35)
      [self pressPointer:PointerButton::Primary];
    return;
  }
  [self releasePointer];
  if (m_drive_touch || m_look_touch) {
    m_drive_touch = m_look_touch = nil;
    m_drive_base.hidden = m_drive_knob.hidden = YES;
    m_steer = m_drive = 0;
    [self sendControls];
  }
  m_mode = mode;
  m_more.selected = NO;
  [self setNeedsLayout];
}

- (CGPoint)pointerCenter:(CGFloat*)span {
  const CGPoint a = [m_pointer_touch locationInView:self];
  if (!m_second_touch)
    return a;
  const CGPoint b = [m_second_touch locationInView:self];
  *span = std::max (32., std::hypot (a.x - b.x, a.y - b.y));
  return CGPointMake ((a.x + b.x) / 2, (a.y + b.y) / 2);
}

- (void)touchesBegan:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  [self syncTouchMode];
  if (m_more.selected)
    [self toggleActions];
  for (UITouch* t in touches) {
    const CGPoint p = [t locationInView:self];
    if (m_mode != TouchMode::direct) {
      UITouch* first = m_pointer_touch;
      if (m_second_touch) {
        [self releasePointer];
        return;
      }
      [self releasePointer];
      m_pointer_touch = first ?: t;
      m_second_touch = first ? t : nil;
      m_moved = first != nil;
      m_last = [self pointerCenter:&m_span];
      m_started = CACurrentMediaTime ();
      if (first && m_mode == TouchMode::adventure)
        [self pressPointer:PointerButton::Middle];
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
  [self syncTouchMode];
  if (m_pointer_touch) {
    CGFloat span = 0;
    const CGPoint next = [self pointerCenter:&span];
    const CGFloat dx = next.x - m_last.x, dy = next.y - m_last.y;
    if (!m_moved && std::hypot (dx, dy) < 10)
      return;
    m_moved = true;
    const auto scroll = [&] (CGFloat ticks) {
      g_game->pointer_scroll (display_points (next.x),
                              display_points (next.y),
                              float (ticks) *
                                moppe::wheel_travel[mp_units::one]);
    };
    if (m_mode == TouchMode::dialog) {
      if (!m_second_touch && std::abs (dy) >= 40) {
        scroll (std::copysign (1., dy));
        m_last = next;
      }
      return;
    }
    if (m_second_touch) {
      if (span != m_span)
        scroll (std::log (span / m_span) / .13);
      m_span = span;
    } else if (!m_held) {
      [self pressPointer:PointerButton::Secondary];
    }
    if (m_held) {
      const auto gain =
        m_held == PointerButton::Secondary && m_mode == TouchMode::adventure
          ? 1.4
          : 1.;
      g_game->pointer_move (display_points (next.x),
                            display_points (next.y),
                            display_points (gain * dx),
                            display_points (gain * dy));
    }
    m_last = next;
    return;
  }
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
    if (t == m_pointer_touch || t == m_second_touch) {
      // Defer taps until lift so camera gestures never set a destination.
      if (t.phase == UITouchPhaseEnded && !m_moved && !m_held &&
          m_mode == g_game->touch_mode ())
        [self pressPointer:PointerButton::Primary];
      [self releasePointer];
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
  [(MoppeTouchView*)view syncTouchMode];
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
