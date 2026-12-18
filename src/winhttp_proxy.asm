EXTERN g_winhttp_procs:QWORD

.code
proxy_DllCanUnloadNow PROC
    jmp qword ptr [g_winhttp_procs + 0]
proxy_DllCanUnloadNow ENDP
proxy_DllGetClassObject PROC
    jmp qword ptr [g_winhttp_procs + 8]
proxy_DllGetClassObject ENDP
proxy_Private1 PROC
    jmp qword ptr [g_winhttp_procs + 16]
proxy_Private1 ENDP
proxy_SvchostPushServiceGlobals PROC
    jmp qword ptr [g_winhttp_procs + 24]
proxy_SvchostPushServiceGlobals ENDP
proxy_WinHttpAddRequestHeaders PROC
    jmp qword ptr [g_winhttp_procs + 32]
proxy_WinHttpAddRequestHeaders ENDP
proxy_WinHttpAddRequestHeadersEx PROC
    jmp qword ptr [g_winhttp_procs + 40]
proxy_WinHttpAddRequestHeadersEx ENDP
proxy_WinHttpAutoProxySvcMain PROC
    jmp qword ptr [g_winhttp_procs + 48]
proxy_WinHttpAutoProxySvcMain ENDP
proxy_WinHttpCheckPlatform PROC
    jmp qword ptr [g_winhttp_procs + 56]
proxy_WinHttpCheckPlatform ENDP
proxy_WinHttpCloseHandle PROC
    jmp qword ptr [g_winhttp_procs + 64]
proxy_WinHttpCloseHandle ENDP
proxy_WinHttpConnect PROC
    jmp qword ptr [g_winhttp_procs + 72]
proxy_WinHttpConnect ENDP
proxy_WinHttpConnectionDeletePolicyEntries PROC
    jmp qword ptr [g_winhttp_procs + 80]
proxy_WinHttpConnectionDeletePolicyEntries ENDP
proxy_WinHttpConnectionDeleteProxyInfo PROC
    jmp qword ptr [g_winhttp_procs + 88]
proxy_WinHttpConnectionDeleteProxyInfo ENDP
proxy_WinHttpConnectionFreeNameList PROC
    jmp qword ptr [g_winhttp_procs + 96]
proxy_WinHttpConnectionFreeNameList ENDP
proxy_WinHttpConnectionFreeProxyInfo PROC
    jmp qword ptr [g_winhttp_procs + 104]
proxy_WinHttpConnectionFreeProxyInfo ENDP
proxy_WinHttpConnectionFreeProxyList PROC
    jmp qword ptr [g_winhttp_procs + 112]
proxy_WinHttpConnectionFreeProxyList ENDP
proxy_WinHttpConnectionGetNameList PROC
    jmp qword ptr [g_winhttp_procs + 120]
proxy_WinHttpConnectionGetNameList ENDP
proxy_WinHttpConnectionGetProxyInfo PROC
    jmp qword ptr [g_winhttp_procs + 128]
proxy_WinHttpConnectionGetProxyInfo ENDP
proxy_WinHttpConnectionGetProxyList PROC
    jmp qword ptr [g_winhttp_procs + 136]
proxy_WinHttpConnectionGetProxyList ENDP
proxy_WinHttpConnectionOnlyConvert PROC
    jmp qword ptr [g_winhttp_procs + 144]
proxy_WinHttpConnectionOnlyConvert ENDP
proxy_WinHttpConnectionOnlyReceive PROC
    jmp qword ptr [g_winhttp_procs + 152]
proxy_WinHttpConnectionOnlyReceive ENDP
proxy_WinHttpConnectionOnlySend PROC
    jmp qword ptr [g_winhttp_procs + 160]
proxy_WinHttpConnectionOnlySend ENDP
proxy_WinHttpConnectionSetPolicyEntries PROC
    jmp qword ptr [g_winhttp_procs + 168]
proxy_WinHttpConnectionSetPolicyEntries ENDP
proxy_WinHttpConnectionSetProxyInfo PROC
    jmp qword ptr [g_winhttp_procs + 176]
proxy_WinHttpConnectionSetProxyInfo ENDP
proxy_WinHttpConnectionUpdateIfIndexTable PROC
    jmp qword ptr [g_winhttp_procs + 184]
proxy_WinHttpConnectionUpdateIfIndexTable ENDP
proxy_WinHttpCrackUrl PROC
    jmp qword ptr [g_winhttp_procs + 192]
proxy_WinHttpCrackUrl ENDP
proxy_WinHttpCreateProxyList PROC
    jmp qword ptr [g_winhttp_procs + 200]
proxy_WinHttpCreateProxyList ENDP
proxy_WinHttpCreateProxyManager PROC
    jmp qword ptr [g_winhttp_procs + 208]
proxy_WinHttpCreateProxyManager ENDP
proxy_WinHttpCreateProxyResolver PROC
    jmp qword ptr [g_winhttp_procs + 216]
proxy_WinHttpCreateProxyResolver ENDP
proxy_WinHttpCreateProxyResult PROC
    jmp qword ptr [g_winhttp_procs + 224]
proxy_WinHttpCreateProxyResult ENDP
proxy_WinHttpCreateUiCompatibleProxyString PROC
    jmp qword ptr [g_winhttp_procs + 232]
proxy_WinHttpCreateUiCompatibleProxyString ENDP
proxy_WinHttpCreateUrl PROC
    jmp qword ptr [g_winhttp_procs + 240]
proxy_WinHttpCreateUrl ENDP
proxy_WinHttpDetectAutoProxyConfigUrl PROC
    jmp qword ptr [g_winhttp_procs + 248]
proxy_WinHttpDetectAutoProxyConfigUrl ENDP
proxy_WinHttpFreeProxyResult PROC
    jmp qword ptr [g_winhttp_procs + 256]
proxy_WinHttpFreeProxyResult ENDP
proxy_WinHttpFreeProxyResultEx PROC
    jmp qword ptr [g_winhttp_procs + 264]
proxy_WinHttpFreeProxyResultEx ENDP
proxy_WinHttpFreeProxySettings PROC
    jmp qword ptr [g_winhttp_procs + 272]
proxy_WinHttpFreeProxySettings ENDP
proxy_WinHttpFreeProxySettingsEx PROC
    jmp qword ptr [g_winhttp_procs + 280]
proxy_WinHttpFreeProxySettingsEx ENDP
proxy_WinHttpFreeQueryConnectionGroupResult PROC
    jmp qword ptr [g_winhttp_procs + 288]
proxy_WinHttpFreeQueryConnectionGroupResult ENDP
proxy_WinHttpGetDefaultProxyConfiguration PROC
    jmp qword ptr [g_winhttp_procs + 296]
proxy_WinHttpGetDefaultProxyConfiguration ENDP
proxy_WinHttpGetIEProxyConfigForCurrentUser PROC
    jmp qword ptr [g_winhttp_procs + 304]
proxy_WinHttpGetIEProxyConfigForCurrentUser ENDP
proxy_WinHttpGetProxyForUrl PROC
    jmp qword ptr [g_winhttp_procs + 312]
proxy_WinHttpGetProxyForUrl ENDP
proxy_WinHttpGetProxyForUrlEx PROC
    jmp qword ptr [g_winhttp_procs + 320]
proxy_WinHttpGetProxyForUrlEx ENDP
proxy_WinHttpGetProxyForUrlEx2 PROC
    jmp qword ptr [g_winhttp_procs + 328]
proxy_WinHttpGetProxyForUrlEx2 ENDP
proxy_WinHttpGetProxyForUrlHvsi PROC
    jmp qword ptr [g_winhttp_procs + 336]
proxy_WinHttpGetProxyForUrlHvsi ENDP
proxy_WinHttpGetProxyResult PROC
    jmp qword ptr [g_winhttp_procs + 344]
proxy_WinHttpGetProxyResult ENDP
proxy_WinHttpGetProxyResultEx PROC
    jmp qword ptr [g_winhttp_procs + 352]
proxy_WinHttpGetProxyResultEx ENDP
proxy_WinHttpGetProxySettingsEx PROC
    jmp qword ptr [g_winhttp_procs + 360]
proxy_WinHttpGetProxySettingsEx ENDP
proxy_WinHttpGetProxySettingsResultEx PROC
    jmp qword ptr [g_winhttp_procs + 368]
proxy_WinHttpGetProxySettingsResultEx ENDP
proxy_WinHttpGetProxySettingsVersion PROC
    jmp qword ptr [g_winhttp_procs + 376]
proxy_WinHttpGetProxySettingsVersion ENDP
proxy_WinHttpGetTunnelSocket PROC
    jmp qword ptr [g_winhttp_procs + 384]
proxy_WinHttpGetTunnelSocket ENDP
proxy_WinHttpOpen PROC
    jmp qword ptr [g_winhttp_procs + 392]
proxy_WinHttpOpen ENDP
proxy_WinHttpOpenRequest PROC
    jmp qword ptr [g_winhttp_procs + 400]
proxy_WinHttpOpenRequest ENDP
proxy_WinHttpPacJsWorkerMain PROC
    jmp qword ptr [g_winhttp_procs + 408]
proxy_WinHttpPacJsWorkerMain ENDP
proxy_WinHttpProbeConnectivity PROC
    jmp qword ptr [g_winhttp_procs + 416]
proxy_WinHttpProbeConnectivity ENDP
proxy_WinHttpProtocolCompleteUpgrade PROC
    jmp qword ptr [g_winhttp_procs + 424]
proxy_WinHttpProtocolCompleteUpgrade ENDP
proxy_WinHttpProtocolReceive PROC
    jmp qword ptr [g_winhttp_procs + 432]
proxy_WinHttpProtocolReceive ENDP
proxy_WinHttpProtocolSend PROC
    jmp qword ptr [g_winhttp_procs + 440]
proxy_WinHttpProtocolSend ENDP
proxy_WinHttpQueryAuthSchemes PROC
    jmp qword ptr [g_winhttp_procs + 448]
proxy_WinHttpQueryAuthSchemes ENDP
proxy_WinHttpQueryConnectionGroup PROC
    jmp qword ptr [g_winhttp_procs + 456]
proxy_WinHttpQueryConnectionGroup ENDP
proxy_WinHttpQueryDataAvailable PROC
    jmp qword ptr [g_winhttp_procs + 464]
proxy_WinHttpQueryDataAvailable ENDP
proxy_WinHttpQueryHeaders PROC
    jmp qword ptr [g_winhttp_procs + 472]
proxy_WinHttpQueryHeaders ENDP
proxy_WinHttpQueryHeadersEx PROC
    jmp qword ptr [g_winhttp_procs + 480]
proxy_WinHttpQueryHeadersEx ENDP
proxy_WinHttpQueryOption PROC
    jmp qword ptr [g_winhttp_procs + 488]
proxy_WinHttpQueryOption ENDP
proxy_WinHttpReadData PROC
    jmp qword ptr [g_winhttp_procs + 496]
proxy_WinHttpReadData ENDP
proxy_WinHttpReadDataEx PROC
    jmp qword ptr [g_winhttp_procs + 504]
proxy_WinHttpReadDataEx ENDP
proxy_WinHttpReadProxySettings PROC
    jmp qword ptr [g_winhttp_procs + 512]
proxy_WinHttpReadProxySettings ENDP
proxy_WinHttpReadProxySettingsHvsi PROC
    jmp qword ptr [g_winhttp_procs + 520]
proxy_WinHttpReadProxySettingsHvsi ENDP
proxy_WinHttpReceiveResponse PROC
    jmp qword ptr [g_winhttp_procs + 528]
proxy_WinHttpReceiveResponse ENDP
proxy_WinHttpRefreshProxySettings PROC
    jmp qword ptr [g_winhttp_procs + 536]
proxy_WinHttpRefreshProxySettings ENDP
proxy_WinHttpRegisterProxyChangeNotification PROC
    jmp qword ptr [g_winhttp_procs + 544]
proxy_WinHttpRegisterProxyChangeNotification ENDP
proxy_WinHttpResetAutoProxy PROC
    jmp qword ptr [g_winhttp_procs + 552]
proxy_WinHttpResetAutoProxy ENDP
proxy_WinHttpResolverGetProxyForUrl PROC
    jmp qword ptr [g_winhttp_procs + 560]
proxy_WinHttpResolverGetProxyForUrl ENDP
proxy_WinHttpSaveProxyCredentials PROC
    jmp qword ptr [g_winhttp_procs + 568]
proxy_WinHttpSaveProxyCredentials ENDP
proxy_WinHttpSendRequest PROC
    jmp qword ptr [g_winhttp_procs + 576]
proxy_WinHttpSendRequest ENDP
proxy_WinHttpSetCredentials PROC
    jmp qword ptr [g_winhttp_procs + 584]
proxy_WinHttpSetCredentials ENDP
proxy_WinHttpSetDefaultProxyConfiguration PROC
    jmp qword ptr [g_winhttp_procs + 592]
proxy_WinHttpSetDefaultProxyConfiguration ENDP
proxy_WinHttpSetOption PROC
    jmp qword ptr [g_winhttp_procs + 600]
proxy_WinHttpSetOption ENDP
proxy_WinHttpSetProxySettingsPerUser PROC
    jmp qword ptr [g_winhttp_procs + 608]
proxy_WinHttpSetProxySettingsPerUser ENDP
proxy_WinHttpSetSecureLegacyServersAppCompat PROC
    jmp qword ptr [g_winhttp_procs + 616]
proxy_WinHttpSetSecureLegacyServersAppCompat ENDP
proxy_WinHttpSetStatusCallback PROC
    jmp qword ptr [g_winhttp_procs + 624]
proxy_WinHttpSetStatusCallback ENDP
proxy_WinHttpSetTimeouts PROC
    jmp qword ptr [g_winhttp_procs + 632]
proxy_WinHttpSetTimeouts ENDP
proxy_WinHttpTimeFromSystemTime PROC
    jmp qword ptr [g_winhttp_procs + 640]
proxy_WinHttpTimeFromSystemTime ENDP
proxy_WinHttpTimeToSystemTime PROC
    jmp qword ptr [g_winhttp_procs + 648]
proxy_WinHttpTimeToSystemTime ENDP
proxy_WinHttpUnregisterProxyChangeNotification PROC
    jmp qword ptr [g_winhttp_procs + 656]
proxy_WinHttpUnregisterProxyChangeNotification ENDP
proxy_WinHttpWebSocketClose PROC
    jmp qword ptr [g_winhttp_procs + 664]
proxy_WinHttpWebSocketClose ENDP
proxy_WinHttpWebSocketCompleteUpgrade PROC
    jmp qword ptr [g_winhttp_procs + 672]
proxy_WinHttpWebSocketCompleteUpgrade ENDP
proxy_WinHttpWebSocketQueryCloseStatus PROC
    jmp qword ptr [g_winhttp_procs + 680]
proxy_WinHttpWebSocketQueryCloseStatus ENDP
proxy_WinHttpWebSocketReceive PROC
    jmp qword ptr [g_winhttp_procs + 688]
proxy_WinHttpWebSocketReceive ENDP
proxy_WinHttpWebSocketSend PROC
    jmp qword ptr [g_winhttp_procs + 696]
proxy_WinHttpWebSocketSend ENDP
proxy_WinHttpWebSocketShutdown PROC
    jmp qword ptr [g_winhttp_procs + 704]
proxy_WinHttpWebSocketShutdown ENDP
proxy_WinHttpWriteData PROC
    jmp qword ptr [g_winhttp_procs + 712]
proxy_WinHttpWriteData ENDP
proxy_WinHttpWriteProxySettings PROC
    jmp qword ptr [g_winhttp_procs + 720]
proxy_WinHttpWriteProxySettings ENDP

END
