/*
 * Infomaniak kDrive - Desktop
 * Copyright (C) 2023-2026 Infomaniak Network SA
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

using CodeArt.MatomoTracking;
using DynamicData;
using Infomaniak.kDrive.Analytics;
using Infomaniak.kDrive.Monitoring;
using Infomaniak.kDrive.OnBoarding;
using Infomaniak.kDrive.ServerCommunication.Interfaces;
using Infomaniak.kDrive.ServerCommunication.Services;
using Infomaniak.kDrive.TrayIcon;
using Infomaniak.kDrive.ViewModels;
using Microsoft.Extensions.Configuration;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Security.Authentication.OAuth;
using Microsoft.UI.Xaml;
using Microsoft.Win32;
using Microsoft.Windows.AppLifecycle;
using System;
using System.Diagnostics;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;

namespace Infomaniak.kDrive
{
    public partial class App : Application
    {
        private const string OAuthProtocolPrefix = "kdrive://auth-desktop";

        private AppInstance _mainInstance = AppInstance.FindOrRegisterForKey("com.infomaniak.kdrive.client");
        private Window? _currentWindow;
        private UpdateWindow? _updateWindow;

        public Window? CurrentWindow
        {
            get => _currentWindow;
            private set => _currentWindow = value;
        }

        private static IServiceProvider? _serviceProvider = null;
        internal static IServiceProvider ServiceProvider => _serviceProvider ?? throw new InvalidOperationException("Service provider is not initialized.");

        /* 
         * Application-wide constants instance.
         * 
         * By default, the app uses ProductionAppConstants. For testing purposes, you can switch to a custom instance 
         * with mock or staging values by returning a CustomAppConstants instead.
         * 
         * Example for testing:
         * internal static IAppConstants Constants => new CustomAppConstants(
         *     new ProductionSentry(),
         *     new ProductionKSuite());
         */

        internal static IAppConstants Constants = new ProductionAppConstants();

        internal App()
        {
            var services = new ServiceCollection();
            services.AddSingleton<AppModel>();
            services.AddSingleton<FileOpeningWindowPresenter>();
            services.AddSingleton<IKeychainStore, WindowsKeychainStore>();
            services.AddSingleton<IServerCommClient, TcpServerCommClient>();
            services.AddSingleton<IServerCommService, ServerCommService>();
            services.AddSingleton<IUriStore, DefaultUriStore>();
            services.AddSingleton<AppStateService>();
            services.AddSingleton<UserDefaults>();
            services.AddSingleton<TrayIconManager>();
            services.AddSingleton<NotificationManager>();
            var configuration = new ConfigurationBuilder().Build();
            services.AddSingleton<IConfiguration>(configuration);
            services.AddMatomoTracking(options =>
            {
                options.MatomoHostname = Constants.Matomo.Host;
                options.SiteId = Constants.Matomo.SiteId;
            });
            services.AddSingleton<IAnalyticsService, MatomoService>();
            services.AddSingleton<IMonitoringService, SentryMonitoringService>();
            _serviceProvider = services.BuildServiceProvider();
            AppDomain.CurrentDomain.ProcessExit += new EventHandler(OnProcessExit);

            ServiceProvider.GetRequiredService<IMonitoringService>().Start();
            InitializeComponent();
            Logger.LogInfo("Application started");
        }

        protected override async void OnLaunched(LaunchActivatedEventArgs args)
        {
            // async void swallows exceptions: any failure during launch must be caught here,
            // otherwise the client dies silently before its first loggable step.
            try
            {
                await LaunchAsync(args);
            }
            catch (Exception ex)
            {
                Logger.LogFatal($"Unhandled exception during launch: {ex}", "App: Unhandled exception during launch");
                ExitApplication();
            }
        }

        private async Task LaunchAsync(LaunchActivatedEventArgs args)
        {
            var isMainInstance = _mainInstance == AppInstance.GetCurrent();
            string[] arguments = Environment.GetCommandLineArgs();
            Logger.LogInfo($"Launching startup sequence (main instance: {isMainInstance}, {arguments.Length} command line argument(s)).");

            if (arguments.Length > 1)
            {
                // Windows is case-insensitive on protocol names, so accept any casing of the prefix.
                var oauthArg = arguments.FirstOrDefault(arg => arg.StartsWith(OAuthProtocolPrefix, StringComparison.OrdinalIgnoreCase), "");
                if (oauthArg != "")
                {
                    HandleOAuthProtocolActivation(oauthArg);
                    ExitApplication();
                    return;
                }

                // The client is the registered handler of the kdrive scheme, but file opening deeplinks are handled by the server,
                // which forwards them to its running instance if any. The main instance must keep running, so its key is kept.
                // On a cold launch, the server starts processing the URL while this client is still connecting to it: the
                // server buffers the file opening signals until the connection is ready (AppServer::sendFileOpeningSignalWithRetry),
                // so that no pop-up window of the request is lost.
                var openFileArg = arguments.FirstOrDefault(arg => arg.StartsWith("kdrive://open", StringComparison.OrdinalIgnoreCase), "");
                if (openFileArg != "")
                {
                    Logger.LogInfo("File opening deeplink received, forwarding it to the server.");
                    StartServer($"\"{openFileArg.Replace("\"", "")}\"", releaseMainInstanceKey: false);
                    if (!isMainInstance)
                    {
                        ExitApplication();
                        return;
                    }
                }
                else
                {
                    // The client is the registered handler of the kdrive scheme, but a kdrive-like argument matching
                    // neither recognized prefix is silently ignored, so log it to keep a diagnostic trace.
                    if (arguments.Skip(1).Any(arg => arg.Contains("kdrive", StringComparison.OrdinalIgnoreCase)))
                    {
                        Logger.LogWarning($"A kdrive-like argument was received but did not match the '{OAuthProtocolPrefix}' prefix and was ignored.",
                            "App: Unexpected OAuth activation argument");
                    }

                    if (!isMainInstance)
                    {
                        // if this is not the main instance, we should start the server which will decide to open or not the main window of the main instance
                        StartServer();
                        ExitApplication();
                        return;
                    }
                }

                if (arguments.Contains("--synthesis"))
                {
                    Logger.LogInfo("--synthesis arg detected, opening Synthesis window in foreground.");
                    CreateWindow(CreateWindowOptions.Foreground);
                }
                else if (arguments.Contains("--settings"))
                {
                    Logger.LogInfo("--settings arg detected, opening Settings window in foreground.");
                    CreateWindow(CreateWindowOptions.Foreground | CreateWindowOptions.OpenSettings);
                }
            }

            if (!isMainInstance)
            {
                // if this is not the main instance, we should start the server which will decide to open or not the main window of the main instance
                StartServer();
                ExitApplication();
                return;
            }

            // Register oAuth protocol handler
            RegisterOAuthProtocol();
            Logger.LogInfo("OAuth protocol handler registered");

            // Initialize notifications
            Logger.LogInfo("Initializing notification manager");
            ServiceProvider.GetRequiredService<NotificationManager>().Init();

            // Start presenting the file opening progress before the server communication is initialized: the
            // presenter subscribes to the controller for the whole application lifetime and replays the
            // requests it already tracks, so the pop-up windows are shown whatever the state of the main
            // window (tray-only startup and cold launch included).
            ServiceProvider.GetRequiredService<FileOpeningWindowPresenter>().Start();

            Logger.LogInfo("Connecting to server daemon");
            var serverCommService = ServiceProvider.GetRequiredService<IServerCommService>();
            using (var cts = new CancellationTokenSource(TimeSpan.FromMinutes(5)))
            {
                if (!await serverCommService.Init(cts.Token))
                {
                    Logger.LogFatal("Failed to connect to the server daemon, exiting.");
                    ExitApplication();
                    return;
                }
            }
            Logger.LogInfo("Connected to server daemon");

            Logger.LogInfo("Initializing tray icon");
            ServiceProvider.GetRequiredService<TrayIconManager>().Initialize();

            Logger.LogInfo("Initializing application model");
            AppModel appModel = ServiceProvider.GetRequiredService<AppModel>();
            if (!await appModel.InitializeAsync())
            {
                Logger.LogFatal("Application failed to initialize, exiting.");
                ExitApplication();
                return;
            }

            StartOnboardingIfNeeded();
            appModel.AllSyncs.AsObservableChangeSet()
            .Subscribe(_ =>
            {
                StartOnboardingIfNeeded();
            });
        }

        private static void HandleOAuthProtocolActivation(string oauthArg)
        {
            Uri callbackUri;
            try
            {
                callbackUri = new Uri(oauthArg);
            }
            catch (Exception ex)
            {
                Logger.LogError($"OAuth process failed: activation URI is unparseable ({OAuthCallbackDiagnostics.DescribeUnparseable(oauthArg, ex)}).",
                    "App: Unparseable OAuth activation URI");
                return;
            }

            Logger.LogInfo($"OAuth protocol activation received: {OAuthCallbackDiagnostics.Describe(callbackUri)}.");

            if (OAuth2Manager.CompleteAuthRequest(callbackUri))
            {
                Logger.LogInfo("OAuth process completed, response routed successfully. Terminating the process.");
            }
            else
            {
                Logger.LogWarning($"OAuth process failed. Diagnostics: {OAuthCallbackDiagnostics.Diagnose(callbackUri)}",
                    "App: OAuth response routing failed");
            }
        }

        public enum CreateWindowOptions
        {
            None = 1,
            Foreground = 2,
            CancelOnboarding = 4,
            OpenSettings = 8
        }
        private bool _isCreatingWindow = false;

        public void CreateWindow(CreateWindowOptions options)
        {
            // Prevent reentrant "new MainWindow()" calls (CurrentWindow is only set once the constructor returns).
            if (_isCreatingWindow)
            {
                Logger.LogInfo("CreateWindow called while a window creation is already in progress, skipping to avoid reentrancy.");
                return;
            }

            try
            {
                _isCreatingWindow = true;

                if (CurrentWindow is OnBoardingWindow && options.HasFlag(CreateWindowOptions.CancelOnboarding))
                {
                    CurrentWindow.Close();
                    CurrentWindow = null;
                }

                if (CurrentWindow is null)
                {
                    var appModel = ServiceProvider.GetRequiredService<AppModel>();
                    if (options.HasFlag(CreateWindowOptions.CancelOnboarding) || !StartOnboardingIfNeeded())
                    {
                        CurrentWindow = new MainWindow(options.HasFlag(CreateWindowOptions.OpenSettings) ? typeof(Pages.Settings.SettingsPage) : null);
                    }
                    else
                    {
                        options &= ~CreateWindowOptions.Foreground; // StartOnboarding will handle bringing the window to the front, so we can skip it here to avoid unnecessary calls.
                    }
                }
                else if (CurrentWindow is MainWindow mainWindow && options.HasFlag(CreateWindowOptions.OpenSettings))
                {
                    mainWindow?.AppNavView?.Frame?.Navigate(typeof(Pages.Settings.SettingsPage));
                }
            }
            finally
            {
                _isCreatingWindow = false;
            }

            if (options.HasFlag(CreateWindowOptions.Foreground))
                Utility.BringCurrentWindowToFront();
        }

        async void OnProcessExit(object? sender, EventArgs e)
        {
            await ServiceProvider.GetRequiredService<NotificationManager>().UnregisterAsync();
        }

        private void RegisterOAuthProtocol()
        {
            const string protocol = "kDrive";
            string exe = Environment.ProcessPath ?? "";
            if (exe == "")
            {
                Logger.LogError("Failed to register oauth protocol handler: unable to determine executable path.");
                return;
            }

            using var key = Registry.CurrentUser.CreateSubKey($@"Software\Classes\{protocol}");
            key.SetValue("", $"URL:{protocol} protocol");
            key.SetValue("URL Protocol", "");

            using var icon = Registry.CurrentUser.CreateSubKey($@"Software\Classes\{protocol}\DefaultIcon");
            icon.SetValue("", $"{exe},1");

            using var command = Registry.CurrentUser.CreateSubKey($@"Software\Classes\{protocol}\shell\open\command");
            command.SetValue("", $"\"{exe}\" \"%1\"");
        }

        public void StartOnboarding()
        {
            AppModel.UIThreadDispatcher.TryEnqueue(() =>
            {
                if (CurrentWindow?.GetType() == typeof(OnBoarding.OnBoardingWindow))
                {
                    Logger.LogInfo("OnBoardingWindow is already open, skipping StartOnboarding call.");
                    return;
                }

                var previousWindow = CurrentWindow;
                CurrentWindow = new OnBoarding.OnBoardingWindow();
                previousWindow?.Close();

                ((OnBoarding.OnBoardingWindow)CurrentWindow).Closed += OnOnboardingClosed;
                Utility.BringCurrentWindowToFront();
            });
        }

        private void OnOnboardingClosed(object sender, WindowEventArgs e)
        {
            Logger.LogInfo("OnBoardingWindow closed, restarting MainWindow.");

            var onboardingWindow = (OnBoarding.OnBoardingWindow)sender;
            onboardingWindow.Closed -= OnOnboardingClosed;
            CurrentWindow = null;
            CreateWindow(CreateWindowOptions.CancelOnboarding | CreateWindowOptions.Foreground);
        }

        public bool StartOnboardingIfNeeded()
        {
            var appModel = ServiceProvider.GetRequiredService<AppModel>();

            if (appModel.IsInitialized && !appModel.UpdateRequired && !appModel.AllSyncs.Any() && !(CurrentWindow is OnBoarding.OnBoardingWindow))
            {
                Logger.LogInfo("No users available after initialization, starting onboarding process.");
                StartOnboarding();
                return true;
            }
            return false;
        }

        public static void RestartApplicationWindows()
        {
            Logger.LogInfo($"Restarting all application windows.");
            App app = (App)Current;
            app.CloseUpdateWindow();
            var previousWindow = app.CurrentWindow;
            app.CurrentWindow = null;

            app.CreateWindow(CreateWindowOptions.Foreground | CreateWindowOptions.CancelOnboarding);

            // Closing the last window terminates the app, so it must only be closed after the new window has been created.
            previousWindow?.Close();
        }

        public static void ExitApplication()
        {
            Logger.LogInfo("Exiting application.");
            ServiceProvider.GetRequiredService<IMonitoringService>().Stop();
            Environment.Exit(0);
        }

        public static void StartServer(string arguments = "--synthesis", bool releaseMainInstanceKey = true)
        {
            string serverPath = System.IO.Path.Combine(System.AppContext.BaseDirectory, "..", "kDrive.exe");
            if (!System.IO.File.Exists(serverPath))
            {
#if DEBUG
                Logger.LogInfo($"Server executable not found at {serverPath}. Cannot start server.");
#else
                Logger.LogError($"Server executable not found at {serverPath}. Cannot start server.",
                    "App: Server executable not found");
#endif
                return;
            }

            try
            {
                ProcessStartInfo startInfo = new ProcessStartInfo
                {
                    FileName = serverPath,
                    UseShellExecute = true,
                    CreateNoWindow = true,
                    WindowStyle = ProcessWindowStyle.Hidden,
                    Arguments = arguments
                };

                if (releaseMainInstanceKey && App.Current is App app && app._mainInstance?.IsCurrent == true)
                {
                    AppInstance.GetCurrent().UnregisterKey();
                }

                Process.Start(startInfo);
                Logger.LogInfo($"Server started successfully from {serverPath}.");
            }
            catch (Exception ex)
            {
                Logger.LogError($"Failed to start server from {serverPath}. Exception: {ex.Message}",
                    "App: Failed to start server");
            }
        }

        public static void ExitApplicationAndShutdownServer()
        {
            Logger.LogInfo("Sending exit command to server.");
            App.ServiceProvider.GetRequiredService<IServerCommService>().Exit();
            ExitApplication();
        }

        public void ShowUpdateWindow()
        {

            AppModel.UIThreadDispatcher.TryEnqueue(async () =>
            {
                const int maxRetries = 10;
                int retryCount = 0;

                while (ServiceProvider.GetRequiredService<AppModel>().Settings.UpdateManager.AvailableUpdate is null &&
                           retryCount < maxRetries)
                {
                    Logger.LogInfo($"ShowUpdateWindow called but no available update found, retrying in 1 seconds ({retryCount + 1}/{maxRetries}).");

                    retryCount++;
                    await Task.Delay(TimeSpan.FromSeconds(1));
                }

                if (ServiceProvider.GetRequiredService<AppModel>().Settings.UpdateManager.AvailableUpdate is null)
                {
                    Logger.LogWarning("ShowUpdateWindow aborted after retries because no available update was found.");
                    return;
                }

                if (_updateWindow is null)
                {
                    _updateWindow = new UpdateWindow();
                    _updateWindow.Closed += (s, e) =>
                    {
                        CreateWindow(CreateWindowOptions.None);
                        _updateWindow = null;
                    };
                    _updateWindow.Activate();
                }
                else
                {
                    Logger.LogInfo(
                                   "Update window is already open, bringing existing window to front.");
                }
                Utility.BringWindowToFront(_updateWindow);
            });

        }

        public void CloseUpdateWindow()
        {
            AppModel.UIThreadDispatcher.TryEnqueue(() =>
            {
                if (_updateWindow is not null)
                {
                    _updateWindow.Close();
                    _updateWindow = null;
                }
            });
        }
    }
}
