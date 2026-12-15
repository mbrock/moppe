// A login agent, with no Dock icon. Only the local CLI can change a hold.
import AppKit

struct Snapshot: Decodable {
  struct Job: Decodable {
    let id, scene, state, kind: String
  }
  let host, device: String
  let updated: Double
  let paused_until: Double?
  let capabilities: [String]
  let jobs: [Job]
}

@MainActor
final class QueueMenu: NSObject, NSMenuDelegate {
  let item = NSStatusBar.system.statusItem(withLength: NSStatusItem.variableLength)
  let menu = NSMenu()
  let root = FileManager.default.homeDirectoryForCurrentUser
    .appendingPathComponent(".local/state/moppe-gpu/repo")
  var pending = false
  var failure = false

  override init() {
    super.init()
    menu.delegate = self
    menu.autoenablesItems = false
    item.menu = menu
    item.button?.imagePosition = .imageLeading
    refresh()
    let timer = Timer(timeInterval: 2, target: self, selector: #selector(refresh),
                      userInfo: nil, repeats: true)
    RunLoop.main.add(timer, forMode: .common)
  }

  func snapshot() -> Snapshot? {
    let url = root.appendingPathComponent(".amp/in/gpu/queue.json")
    guard let data = try? Data(contentsOf: url),
          let state = try? JSONDecoder().decode(Snapshot.self, from: data),
          abs(Date().timeIntervalSince1970 - state.updated) < 30 else { return nil }
    return state
  }

  @objc func refresh() {
    let state = snapshot()
    let count = state?.jobs.count ?? 0
    let held = state?.paused_until != nil
    let symbol = state == nil ? "exclamationmark.circle" : held ? "pause.circle.fill" : "cpu"
    let title = state == nil ? "GPU queue offline" : held ? "GPU paused" : "GPU queue"
    item.button?.image = NSImage(systemSymbolName: symbol, accessibilityDescription: title)
    item.button?.title = count > 0 ? " \(count)" : ""
    item.button?.toolTip = "\(title) · \(count) jobs"
  }

  func row(_ text: String, _ symbol: String? = nil, action: Selector? = nil) {
    let entry = NSMenuItem(title: text, action: action, keyEquivalent: "")
    entry.target = self
    entry.isEnabled = action != nil && !pending
    if let symbol {
      entry.image = NSImage(systemSymbolName: symbol, accessibilityDescription: nil)
    }
    menu.addItem(entry)
  }

  func menuNeedsUpdate(_ menu: NSMenu) {
    menu.removeAllItems()
    guard let state = snapshot() else {
      row("GPU queue offline", "exclamationmark.circle")
      row("Check the Moppe worker on this Mac.")
      return
    }
    menu.addItem(.sectionHeader(title: "\(state.host.capitalized) · \(state.device)"))
    if let until = state.paused_until {
      let end = Date(timeIntervalSince1970: until)
      if end.timeIntervalSinceNow > 86400 {
        row("Paused for setup", "pause.circle.fill")
      } else if end.timeIntervalSinceNow > 0 {
        row("Paused until \(end.formatted(date: .omitted, time: .shortened))", "pause.circle.fill")
      } else {
        row("Paused until 10 minutes idle", "pause.circle.fill")
      }
    } else if state.capabilities.isEmpty {
      row("Waiting for a game build", "clock")
    } else if state.jobs.isEmpty {
      row("Ready for jobs", "checkmark.circle")
    }
    for job in state.jobs.prefix(6) {
      let task = job.kind == "record" ? "Record" : "Profile"
      let running = job.state == "running"
      row("\(task) \(job.scene) · \(job.state)", running ? "play.fill" : "clock")
    }
    if state.jobs.count > 6 { row("\(state.jobs.count - 6) more waiting") }
    menu.addItem(.separator())
    if failure { row("Couldn’t change queue. Try again.", "exclamationmark.triangle") }
    if state.paused_until != nil {
      row("Resume Queue", "play.circle", action: #selector(resume))
    } else {
      row("Pause for 1 Hour", "clock", action: #selector(hour))
      row("Pause Until Morning", "moon", action: #selector(overnight))
      if !state.jobs.isEmpty { row("Pausing stops work and keeps its place.") }
    }
  }

  @objc func resume() { run(["release"]) }
  @objc func hour() { run(["take", "--minutes", "60"]) }
  @objc func overnight() { run(["take"]) }

  func run(_ arguments: [String]) {
    guard !pending else { return }
    pending = true
    let process = Process()
    process.executableURL = root.appendingPathComponent("tools/gpu-local")
    process.arguments = arguments
    process.standardOutput = FileHandle.nullDevice
    process.terminationHandler = { child in
      Task { @MainActor in
        self.pending = false
        self.failure = child.terminationStatus != 0
        self.refresh()
      }
    }
    do { try process.run() } catch {
      pending = false
      failure = true
    }
  }
}

let app = NSApplication.shared
app.setActivationPolicy(.accessory)
let queueMenu = QueueMenu()
app.run()
