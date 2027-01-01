import SwiftUI

struct Output {
  let ok: Bool
  let text: String
}

typealias LogUpdate = @MainActor @Sendable (String) -> Void

func run(_ folder: URL, _ args: [String],
         update: LogUpdate? = nil) async -> Output {
  await Task.detached {
    let process = Process()
    process.currentDirectoryURL = folder
    process.executableURL = URL(fileURLWithPath: "/usr/bin/env")
    process.arguments = args
    var env = ProcessInfo.processInfo.environment
    env["PATH"] = NSHomeDirectory() + "/.nix-profile/bin:" +
      "/nix/var/nix/profiles/default/bin:/opt/homebrew/bin:" +
      "/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin"
    env["GIT_TERMINAL_PROMPT"] = "0"
    process.environment = env
    let pipe = Pipe()
    process.standardOutput = pipe
    process.standardError = pipe
    do {
      try process.run()
      var data = Data()
      var nextUpdate = ContinuousClock.now
      while true {
        let chunk = pipe.fileHandleForReading.availableData
        if chunk.isEmpty { break }
        data.append(chunk)
        if data.count > 65536 { data = Data(data.suffix(32768)) }
        if let update, ContinuousClock.now >= nextUpdate {
          await update(String(decoding: data.suffix(8192), as: UTF8.self))
          nextUpdate = .now + .milliseconds(100)
        }
      }
      process.waitUntilExit()
      let text = String(decoding: data, as: UTF8.self)
      return Output(ok: process.terminationStatus == 0,
                    text: text.trimmingCharacters(in: .newlines))
    } catch {
      return Output(ok: false, text: error.localizedDescription)
    }
  }.value
}

// Optional starter.json beside the saves. Each entry selects an existing
// file and can resume a specific player when a world has multiple players.
struct LuvWorld: Decodable {
  let label: String
  let file: String
  let playerID: String?
  let name: String?

  static let directory = ProcessInfo.processInfo.environment["XDG_DATA_HOME"]
    .map { URL(filePath: $0) } ?? URL.homeDirectory.appending(path: ".local/share")
  static let worlds = directory.appending(path: "luvcraft/worlds")

  static func load() throws -> [Self] {
    let url = worlds.appending(path: "starter.json")
    guard FileManager.default.fileExists(atPath: url.path) else { return [] }
    return try JSONDecoder().decode([Self].self, from: Data(contentsOf: url))
  }

  var arguments: [String] {
    var args = ["--world", Self.worlds.appending(path: file).path]
    if let playerID { args += ["--player-id", playerID] }
    if let name { args += ["--name", name] }
    return args
  }
}

struct Project: View {
  let name: String
  var moppe: Bool { name == "Moppe" }
  var folder: URL { URL.homeDirectory.appending(path: name.lowercased()) }
  @AppStorage("moppeVoice") private var voice = true
  @AppStorage("moppeSeason") private var season = "summer"
  @AppStorage("moppeWeather") private var weather = "auto"
  @AppStorage("luvWorld") private var worldFile = ""
  @State private var worlds = [LuvWorld]()
  @State private var worldError = ""
  @State private var branch = ""
  @State private var dirty = false
  @State private var history = [String]()
  @State private var busy = ""
  @State private var message = ""
  @State private var buildLog = ""
  @State private var failed = false
  @State private var logVisible = false
  @State private var details = false
  @Environment(\.controlActiveState) var active

  func refresh() async {
    if !moppe {
      do {
        worlds = try LuvWorld.load()
        if !worlds.contains(where: { $0.file == worldFile }) {
          worldFile = worlds.first?.file ?? ""
        }
        worldError = ""
      } catch {
        worldError = "Cannot read starter.json. " + error.localizedDescription
      }
    }
    let status = await run(folder, ["git", "status", "--porcelain", "-b"])
    let lines = status.text.components(separatedBy: "\n")
    branch = status.ok ? String(lines[0].dropFirst(3))
      .replacingOccurrences(of: #"\.\.\.[^ ]+"#,
                            with: "", options: .regularExpression) : "Unavailable"
    dirty = lines.count > 1
    let log = await run(folder, ["git", "log", "-4", "--format=%h%x09%cr%x09%s"])
    history = log.ok ? log.text.components(separatedBy: "\n") : []
    if !status.ok || !log.ok {
      failed = true
      message = status.ok ? log.text : status.text
    }
  }

  func perform(_ title: String, _ args: [String]) {
    guard busy.isEmpty else { return }
    busy = title
    message = ""
    Task {
      defer { busy = "" }
      let result: Output
      if title == "Building" {
        buildLog = "$ " + args.joined(separator: " ")
        result = await run(folder, args) { output in
          buildLog = output
        }
        buildLog = result.text
      } else {
        result = await run(folder, args)
      }
      failed = !result.ok
      message = result.ok ? (title == "Pulling" ? result.text : "Done")
        : (result.text.isEmpty ? "Command failed" : result.text)
      await refresh()
    }
  }

  var body: some View {
    VStack(alignment: .leading, spacing: 12) {
      HStack(spacing: 12) {
        Group {
          if moppe {
            Image("Moppe").resizable()
          } else {
            ZStack {
              LinearGradient(colors: [.orange, .pink], startPoint: .topLeading,
                             endPoint: .bottomTrailing)
              Image(systemName: "cube.fill").font(.title).foregroundStyle(.white)
            }
          }
        }
        .frame(width: 50, height: 50)
        .clipShape(RoundedRectangle(cornerRadius: 12))
        VStack(alignment: .leading, spacing: 4) {
          Text(moppe ? name : "Luvcraft").font(.title2.bold())
          HStack {
            Label(branch, systemImage: "arrow.triangle.branch")
            if dirty { Text("Local changes").foregroundStyle(.orange) }
          }.font(.callout).foregroundStyle(.secondary)
        }
        Spacer()
        Button {
          NSWorkspace.shared.open(folder)
        } label: { Image(systemName: "folder") }.help("Show in Finder")
        Group {
          Button {
            perform("Pulling", ["/bin/bash",
              Bundle.main.resourceURL!.appending(path: "pull").path])
          } label: { Label("Pull", systemImage: "arrow.down") }
          .help("Fast-forward only. Stashes and restores local edits.")
          if moppe {
            Button("Build") {
              perform("Building", ["make", "moppe"])
            }
            Picker("Season", selection: $season) {
              Label("Auto", systemImage: "calendar").tag("auto")
              Label("Spring", systemImage: "leaf").tag("spring")
              Label("Summer", systemImage: "sun.max").tag("summer")
              Label("Autumn", systemImage: "leaf.fill").tag("autumn")
              Label("Winter", systemImage: "snowflake").tag("winter")
            }
            .labelsHidden().fixedSize()
            .help("Season for the next launch. Auto follows the calendar.")
            Picker("Weather", selection: $weather) {
              Label("Auto", systemImage: "cloud.sun").tag("auto")
              Label("Warm", systemImage: "thermometer.high").tag("clear")
              Label("Cold", systemImage: "thermometer.low").tag("mist")
            }
            .labelsHidden().fixedSize()
            .help("Auto follows the season. Warm clears the sky. Cold adds mist.")
            Button {
              let running = NSRunningApplication.runningApplications(
                withBundleIdentifier: "se.brockman.moppe")
              if let game = running.first {
                game.activate()
                failed = false
                message = "Quit Moppe and start again to apply launch settings."
                return
              }
              var args = ["open"]
              args += ["--env", "MOPPE_VOICE=" + (voice ? "1" : "0")]
              if season != "auto" {
                args += ["--env", "MOPPE_SEASON=\(season)"]
              }
              if weather != "auto" {
                args += ["--env", "MOPPE_WEATHER=\(weather)"]
              }
              perform("Opening", args + ["build/moppe.app"])
            } label: { Label("Start", systemImage: "play.fill") }
            .buttonStyle(.borderedProminent).help("Open the current build")
          } else {
            Button("Build") {
              perform("Building", ["make", "luvcraft"])
            }
            if !worlds.isEmpty {
              Picker("World", selection: $worldFile) {
                ForEach(worlds, id: \.file) { world in
                  Text(world.label).tag(world.file)
                }
              }.pickerStyle(.segmented).fixedSize()
              .help("Close Luvcraft before switching worlds.")
            }
            Button {
              let world = worlds.first { $0.file == worldFile }
              perform("Starting Luvcraft", ["./sly", "play"] + (world?.arguments ?? []))
            } label: { Label("Start", systemImage: "play.fill") }
            .disabled(!worldError.isEmpty)
            .buttonStyle(.borderedProminent).help("Start Luvcraft")
          }
        }.disabled(!busy.isEmpty)
      }
      if moppe {
        HStack {
          Toggle("Voice chat", isOn: $voice).toggleStyle(.switch)
            .controlSize(.small)
          Text("Hold F5 to talk to everyone in multiplayer")
            .font(.callout).foregroundStyle(.secondary)
        }.help("Applies at launch. Relay audio goes to the whole room.")
      }
      if !worldError.isEmpty { Text(worldError).foregroundStyle(.red) }
      Divider()
      ForEach(history, id: \.self) { line in
        let fields = line.components(separatedBy: "\t")
        HStack(spacing: 12) {
          Text(fields[0]).font(.system(.caption, design: .monospaced))
            .foregroundStyle(.secondary).textSelection(.enabled)
          Text(fields.dropFirst(2).joined(separator: " ")).lineLimit(1)
            .help(line)
          Spacer()
          Text(fields.dropFirst().first ?? "").font(.caption)
            .foregroundStyle(.secondary).fixedSize()
        }
      }
      if !buildLog.isEmpty {
        VStack(alignment: .leading, spacing: 3) {
          HStack {
            Text("Build output").font(.caption.bold())
            Spacer()
            Button("View log") { logVisible = true }
              .controlSize(.small)
              .popover(isPresented: $logVisible) {
                ScrollView {
                  Text(buildLog).font(.system(.caption, design: .monospaced))
                    .textSelection(.enabled).padding()
                }.frame(width: 620, height: 360)
              }
            if busy != "Building" {
              Button { buildLog = "" } label: {
                Image(systemName: "xmark.circle")
              }.buttonStyle(.plain).help("Hide build output")
            }
          }
          let lines = buildLog.split(whereSeparator: { $0.isNewline }).suffix(5)
          ForEach(Array(lines.enumerated()), id: \.offset) { _, line in
            Text(String(line)).font(.system(.caption, design: .monospaced))
              .lineLimit(1).truncationMode(.middle).textSelection(.enabled)
          }
        }
        .padding(10)
        .background(.quaternary, in: RoundedRectangle(cornerRadius: 9))
      }
      if !busy.isEmpty {
        HStack { ProgressView().controlSize(.small); Text(busy + "…") }
      } else if !message.isEmpty {
        Button { details = true } label: {
          Label(String(message.split(separator: "\n").last ?? "Details"),
                systemImage: failed ? "exclamationmark.circle" : "checkmark.circle")
            .lineLimit(1).foregroundStyle(failed ? Color.red : Color.secondary)
        }.buttonStyle(.plain)
        .popover(isPresented: $details) {
          ScrollView { Text(message).textSelection(.enabled).padding() }
            .frame(width: 480, height: 250)
        }
      }
    }
    .padding(18)
    .background(.background, in: RoundedRectangle(cornerRadius: 18))
    .task(id: active) { await refresh() }
    .onReceive(NotificationCenter.default.publisher(for: .refreshProjects)) {
      _ in Task { await refresh() }
    }
  }
}

extension Notification.Name {
  static let refreshProjects = Notification.Name("refreshProjects")
}

@main
struct Starter: App {
  var body: some Scene {
    Window("Starter", id: "starter") {
      VStack(spacing: 14) {
        Project(name: "Moppe")
        Project(name: "Luv")
      }.padding().frame(minWidth: 650, idealWidth: 720)
        .toolbar {
          Button {
            NotificationCenter.default.post(name: .refreshProjects, object: nil)
          } label: { Label("Refresh", systemImage: "arrow.clockwise") }
          .keyboardShortcut("r")
        }
    }.windowResizability(.contentSize)
  }
}
