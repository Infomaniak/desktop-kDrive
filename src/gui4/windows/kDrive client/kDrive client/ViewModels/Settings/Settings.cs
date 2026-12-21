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
using Infomaniak.kDrive.Monitoring;
using Infomaniak.kDrive.ServerCommunication.Interfaces;
using Infomaniak.kDrive.Types;
using Microsoft.Extensions.DependencyInjection;
using System.Threading;
using System.Threading.Tasks;

namespace Infomaniak.kDrive.ViewModels
{
    public class Settings : UISafeObservableObject
    {
        public UpdateManager UpdateManager { get; } = new UpdateManager();
        public LogUploadManager LogUploadManager { get; } = new LogUploadManager();

        public Language Language
        {
            get => field;
            set
            {
                if (SetPropertyInUIThread(ref field, value))
                    Localizer.Instance.SetLanguage(value);
            }
        } = Language.Default;

        public bool RestartRequiredForLanguageChange
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public bool AutoStart
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }
        public bool MoveToTrash
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }
        public NotificationsDisabled NotificationsDisabled
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = NotificationsDisabled.Never;

        public Logger.Level LogLevel
        {
            get => field;
            set
            {
                SetPropertyInUIThread(ref field, value);
                LogEnabled = value != Logger.Level.None;
                ExtendedLogEnabled = value == Logger.Level.Extended;
            }
        } = Logger.Level.Debug;

        public bool LogEnabled
        {
            get => field;
            private set => SetPropertyInUIThread(ref field, value);
        } = true;

        public bool ExtendedLogEnabled
        {
            get => field;
            private set => SetPropertyInUIThread(ref field, value);
        } = true;

        public bool PurgeOldLogs
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = true;

        public ProxyConfig ProxyConfig
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = new ProxyConfig();

        public AppVersion AppVersion { get; } = AppVersion.Current();

        public bool MatomoEnabled
        {
            get => field;
            set
            {
                App.ServiceProvider.GetRequiredService<UserDefaults>().SetValue(nameof(MatomoEnabled), value);
                SetPropertyInUIThread(ref field, value);
            }
        } = true;

        public bool SentryEnabled
        {
            get => field;
            set
            {
                App.ServiceProvider.GetRequiredService<UserDefaults>().SetValue(nameof(SentryEnabled), value);
                if (SetPropertyInUIThread(ref field, value))
                    if (value)
                        App.ServiceProvider.GetRequiredService<IMonitoringService>().Start();
                    else
                        App.ServiceProvider.GetRequiredService<IMonitoringService>().Stop();
            }
        }
        public AppNotificationAvailability AppNotificationAvailability => App.ServiceProvider.GetRequiredService<NotificationManager>().Availability;
        public bool ShowNotificationsSettings => AppNotificationAvailability != AppNotificationAvailability.NotSupportedByOS;
        public bool NotificationsAuthorizedInSystemSettings => AppNotificationAvailability == AppNotificationAvailability.Available;

        public async Task<bool> ChangeAutoStart(bool activated)
        {
            if (AutoStart == activated)
                return true;

            AutoStart = activated;
            if (!await App.ServiceProvider.GetRequiredService<IServerCommService>().SaveSettings(CancellationToken.None))
            {
                AutoStart = !activated;
                return false;
            }
            return true;
        }

        public async Task<bool> ChangeNotificationsDisabled(NotificationsDisabled notificationsDisabled)
        {
            if (NotificationsDisabled == notificationsDisabled)
                return true;

            var previousState = NotificationsDisabled;
            NotificationsDisabled = notificationsDisabled;
            if (!await App.ServiceProvider.GetRequiredService<IServerCommService>().SaveSettings(CancellationToken.None))
            {
                NotificationsDisabled = previousState;
                return false;
            }
            return true;
        }

        public async Task<bool> ChangeMoveToTrash(bool activated)
        {
            if (MoveToTrash == activated)
                return true;

            MoveToTrash = activated;
            if (!await App.ServiceProvider.GetRequiredService<IServerCommService>().SaveSettings(CancellationToken.None))
            {
                MoveToTrash = !activated;
                return false;
            }
            return true;
        }

        public async Task<bool> ChangeMatomoEnabled(bool enabled)
        {
            if (MatomoEnabled == enabled)
                return true;

            MatomoEnabled = enabled;
            if (!await App.ServiceProvider.GetRequiredService<IServerCommService>().SaveSettings(CancellationToken.None))
            {
                MatomoEnabled = !enabled;
                return false;
            }
            return true;
        }

        public async Task<bool> ChangeSentryEnabled(bool enabled)
        {
            if (SentryEnabled == enabled)
                return true;

            SentryEnabled = enabled;
            if (!await App.ServiceProvider.GetRequiredService<IServerCommService>().SaveSettings(CancellationToken.None))
            {
                SentryEnabled = !enabled;
                return false;
            }
            return true;
        }

        public async Task<bool> ChangeProxyType(ProxyType newType)
        {
            if (ProxyConfig.Type == newType)
                return true;

            var previousType = ProxyConfig.Type;
            ProxyConfig.Type = newType;
            if (!await App.ServiceProvider.GetRequiredService<IServerCommService>().SaveSettings(CancellationToken.None))
            {
                ProxyConfig.Type = previousType;
                return false;
            }
            return true;
        }

        public async Task<bool> ChangeProxyConfiguration(string hostName, int port, bool needsAuth, string user, string pwd)
        {
            if (ProxyConfig.HostName == hostName && ProxyConfig.Port == port && ProxyConfig.NeedsAuth == needsAuth && ProxyConfig.User == user && ProxyConfig.Pwd == pwd)
                return true;

            var PreviousConfig = ProxyConfig.Clone();
            ProxyConfig.HostName = hostName;
            ProxyConfig.Port = port;
            ProxyConfig.NeedsAuth = needsAuth;
            ProxyConfig.User = user;
            ProxyConfig.Pwd = pwd;
            if (!await App.ServiceProvider.GetRequiredService<IServerCommService>().SaveSettings(CancellationToken.None))
            {
                ProxyConfig.HostName = PreviousConfig.HostName;
                ProxyConfig.Port = PreviousConfig.Port;
                ProxyConfig.NeedsAuth = PreviousConfig.NeedsAuth;
                ProxyConfig.User = PreviousConfig.User;
                ProxyConfig.Pwd = PreviousConfig.Pwd;
                return false;
            }
            return true;
        }

        public async Task<bool> ChangeLogLevel(Logger.Level newLevel)
        {
            if (LogLevel == newLevel)
                return true;

            var previousLogLevel = LogLevel;
            LogLevel = newLevel;
            if (!await App.ServiceProvider.GetRequiredService<IServerCommService>().SaveSettings(CancellationToken.None))
            {
                LogLevel = previousLogLevel;
                return false;
            }
            return true;
        }

        public async Task<bool> ChangePurgeOldLog(bool enabled)
        {
            if (PurgeOldLogs == enabled)
                return true;

            PurgeOldLogs = enabled;
            if (!await App.ServiceProvider.GetRequiredService<IServerCommService>().SaveSettings(CancellationToken.None))
            {
                PurgeOldLogs = !enabled;
                return false;
            }
            return true;
        }

        public async Task<bool> ChangeLanguage(Language newLanguage)
        {
            if (Language == newLanguage)
                return true;

            var previousLanguage = Language;
            Language = newLanguage;
            if (!await App.ServiceProvider.GetRequiredService<IServerCommService>().SaveSettings(CancellationToken.None))
            {
                Language = previousLanguage;
                return false;
            }
            RestartRequiredForLanguageChange = true;
            return true;
        }

        public void RefreshAppNotificationAvailability()
        {
            OnPropertyChanged(nameof(ShowNotificationsSettings));
            OnPropertyChanged(nameof(NotificationsAuthorizedInSystemSettings));
        }
    }
}
