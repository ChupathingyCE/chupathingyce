/* h2xdk/xonline.h: Xbox Live (XOnline) and voice (XHV) declarations the
   Halo 2 decompilation uses. Our own declarations, NOT an XDK header.

   Types: field names as the decompiled sources (upstream src/) use them;
   layouts from public Xbox Live documentation where known, else the
   smallest layout that satisfies the sources' own size checks (each such
   type says so). Functions: every XOnline/XHV call is an offline stub in
   the native port for now, so they are declared variadic (cdecl) with
   their return type only; the generated stubs (tools/native_boot) log and
   return "unavailable". Exact prototypes come with a real service. */
#ifndef H2XDK_XONLINE_H
#define H2XDK_XONLINE_H

#include "xnet.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The XOnline structures are byte-packed: the sources' own size checks
   (sizeof(XONLINE_TEAM) == 0x6a2, s_slot_update_view == 0xc70) only fit a
   packed layout. Sizes are fitted to those checks; field order beyond the
   fields the sources name is a guess, marked "reserved". */
#pragma pack(push, 1)

/* ---------- identities */
typedef struct _XUID { ULONGLONG qwUserID; DWORD dwUserFlags; } XUID, *PXUID;
#define XONLINE_GAMERTAG_SIZE 16
#define XONLINE_PASSCODE_LENGTH 4
#define XONLINE_MAX_LOGON_USERS 4
#define XONLINE_USER_RESERVED_SIZE 72
#define MAX_FRIENDS 100
#define MAX_MUTELISTUSERS 250
#define MAX_STATEDATA_SIZE 32
#define XONLINE_MAX_TEAM_COUNT 8
typedef struct _XONLINE_USER {
	XUID xuid;
	CHAR szGamertag[XONLINE_GAMERTAG_SIZE];
	DWORD dwUserOptions;
	BYTE passcode[XONLINE_PASSCODE_LENGTH];
	BYTE reserved[XONLINE_USER_RESERVED_SIZE];
	HRESULT hr;
} XONLINE_USER, *PXONLINE_USER;
#define XONLINE_USER_OPTION_REQUIRE_PASSCODE 0x00000001
#define XONLINE_USER_GUEST_MASK 0x00000003
#define XONLINE_PASSCODE_DPAD_UP 1
#define XONLINE_PASSCODE_DPAD_DOWN 2
#define XONLINE_PASSCODE_DPAD_LEFT 3
#define XONLINE_PASSCODE_DPAD_RIGHT 4
#define XONLINE_PASSCODE_GAMEPAD_X 5
#define XONLINE_PASSCODE_GAMEPAD_Y 6
#define XONLINE_PASSCODE_GAMEPAD_LEFT_TRIGGER 9
#define XONLINE_PASSCODE_GAMEPAD_RIGHT_TRIGGER 10

typedef struct _XONLINE_FRIEND {
	XUID xuid;
	CHAR szGamertag[XONLINE_GAMERTAG_SIZE];
	DWORD dwFriendState;
	XNKID sessionID;
	DWORD dwTitleID;
	FILETIME gameinviteTime;
	BYTE StateDataSize;
	BYTE StateData[MAX_STATEDATA_SIZE];
} XONLINE_FRIEND, *PXONLINE_FRIEND;
#define XONLINE_FRIENDSTATE_FLAG_NONE 0x00000000
#define XONLINE_FRIENDSTATE_FLAG_ONLINE 0x00000001
#define XONLINE_FRIENDSTATE_FLAG_PLAYING 0x00000002
#define XONLINE_FRIENDSTATE_FLAG_CLOAKED 0x00000004
#define XONLINE_FRIENDSTATE_FLAG_VOICE 0x00000008
#define XONLINE_FRIENDSTATE_FLAG_JOINABLE 0x00000010
#define XONLINE_FRIENDSTATE_FLAG_SENTINVITE 0x04000000
#define XONLINE_FRIENDSTATE_FLAG_RECEIVEDINVITE 0x08000000
#define XONLINE_FRIENDSTATE_FLAG_INVITEACCEPTED 0x10000000
#define XONLINE_FRIENDSTATE_FLAG_INVITEREJECTED 0x20000000
#define XONLINE_FRIENDSTATE_FLAG_SENTREQUEST 0x40000000
#define XONLINE_FRIENDSTATE_FLAG_RECEIVEDREQUEST 0x80000000
#define XONLINE_PRESENCE_FLAG_ONLINE XONLINE_FRIENDSTATE_FLAG_ONLINE
#define XONLINE_PRESENCE_FLAG_PLAYING XONLINE_FRIENDSTATE_FLAG_PLAYING
#define XONLINE_PRESENCE_FLAG_VOICE XONLINE_FRIENDSTATE_FLAG_VOICE
#define XONLINE_PRESENCE_FLAG_JOINABLE XONLINE_FRIENDSTATE_FLAG_JOINABLE
#define XONLINE_PRESENCE_FLAG_RECEIVEDINVITE XONLINE_FRIENDSTATE_FLAG_RECEIVEDINVITE
#define XONLINE_PRESENCE_FLAG_RECEIVEDREQUEST XONLINE_FRIENDSTATE_FLAG_RECEIVEDREQUEST
#define XONLINE_PRESENCE_FLAG_RECEIVEDCOMPREQUEST 0x00010000
#define XONLINE_PRESENCE_FLAG_RECEIVEDCOMPREMINDER 0x00020000
#define XONLINE_PRESENCE_FLAG_RECEIVEDTEAMRECRUIT 0x00040000
#define XONLINE_PRESENCE_FLAG_RECEIVEDTITLECUSTOM 0x00080000

typedef struct _XONLINE_PRESENCE {
	XUID xuid;
	DWORD dwUserState;
	XNKID SessionID;
	DWORD dwTitleID;
	FILETIME ftUserTime;
	DWORD StateDataSize;
	BYTE StateData[MAX_STATEDATA_SIZE];
} XONLINE_PRESENCE, *PXONLINE_PRESENCE;

typedef struct _XONLINE_MUTELISTUSER { XUID xuid; DWORD dwReserved; } XONLINE_MUTELISTUSER, *PXONLINE_MUTELISTUSER;

typedef struct _XONLINE_ACCEPTED_GAMEINVITE {
	XONLINE_FRIEND InvitingFriend;
	XUID xuidAcceptedFriend;
	FILETIME InviteAcceptTime;
	XNKID sessionID;
} XONLINE_ACCEPTED_GAMEINVITE, *PXONLINE_ACCEPTED_GAMEINVITE;
#define XONLINE_ACCEPTED_GAMEINVITE_EXPIRATION_INTERVAL (4 * 60 * 60)

typedef struct _XONLINE_GAMEINVITE_ANSWER_INFO {
	XUID xuidInvitingUser;
	CHAR szInvitingUserGamertag[XONLINE_GAMERTAG_SIZE];
	DWORD dwTitleID;
	XNKID SessionID;
	FILETIME GameInviteTime;
	DWORD dwMessageID;
	DWORD dwMessageFlags;
	DWORD dwSenderContext;
} XONLINE_GAMEINVITE_ANSWER_INFO, *PXONLINE_GAMEINVITE_ANSWER_INFO;

typedef enum { XONLINE_REQUEST_NO = 0, XONLINE_REQUEST_YES = 1, XONLINE_REQUEST_BLOCK = 2 } XONLINE_REQUEST_ANSWER_TYPE;
typedef enum { XONLINE_GAMEINVITE_NO = 0, XONLINE_GAMEINVITE_YES = 1, XONLINE_GAMEINVITE_REMOVE = 2 } XONLINE_GAMEINVITE_ANSWER_TYPE;
typedef enum { XONLINE_PEER_ANSWER_NO = 0, XONLINE_PEER_ANSWER_YES = 1, XONLINE_PEER_ANSWER_NEVER = 2 } XONLINE_PEER_ANSWER_TYPE;
typedef enum { XONLINE_NAT_OPEN = 1, XONLINE_NAT_MODERATE = 2, XONLINE_NAT_STRICT = 3 } XONLINE_NAT_TYPE;
typedef enum {
	XONLINE_FEEDBACK_NEG_NICKNAME = 0,
	XONLINE_FEEDBACK_NEG_GAMEPLAY,
	XONLINE_FEEDBACK_NEG_SCREAMING,
	XONLINE_FEEDBACK_NEG_HARASSMENT,
	XONLINE_FEEDBACK_NEG_LEWDNESS,
	XONLINE_FEEDBACK_POS_ATTITUDE,
	XONLINE_FEEDBACK_POS_SESSION,
	XONLINE_FEEDBACK_NUM_TYPES
} XONLINE_FEEDBACK_TYPE;
typedef struct _XONLINE_FEEDBACK_PARAMS { LPCWSTR lpStringParam; } XONLINE_FEEDBACK_PARAMS, *PXONLINE_FEEDBACK_PARAMS;

/* ---------- tasks, services, logon */
typedef struct XONLINETASK_CONTEXT *XONLINETASK_HANDLE, **PXONLINETASK_HANDLE;
typedef struct XONLINE_MSG_CONTEXT *XONLINE_MSG_HANDLE, **PXONLINE_MSG_HANDLE;
typedef struct _XONLINE_SERVICE_INFO { DWORD dwServiceID; IN_ADDR serviceIP; WORD wServicePort; WORD wReserved; } XONLINE_SERVICE_INFO, *PXONLINE_SERVICE_INFO;
typedef struct _XONLINE_STARTUP_PARAMS { DWORD dwReserved; } XONLINE_STARTUP_PARAMS, *PXONLINE_STARTUP_PARAMS;
typedef struct _XONLINE_LOGON_STATE { BYTE Data[0x20]; } XONLINE_LOGON_STATE, *PXONLINE_LOGON_STATE; /* opaque here */
typedef struct _XONLINE_NOTIFICATION_EX_INFO {
	BYTE bMessageType;
	DWORD dwMessageID;
	DWORD dwNotifyFlags;
	XUID xuid;
	DWORD dwTitleID;
	DWORD dwStateSize;
	BYTE StateData[MAX_STATEDATA_SIZE];
} XONLINE_NOTIFICATION_EX_INFO, *PXONLINE_NOTIFICATION_EX_INFO;

#define XONLINE_S_LOGON_CONNECTION_ESTABLISHED ((HRESULT)0x001510F0L)
#define XONLINE_S_LOGON_DISCONNECTED ((HRESULT)0x001510F1L)
#define XONLINE_S_LOGON_USER_HAS_MESSAGE ((HRESULT)0x001510F2L)
#define XONLINE_E_LOGON_NO_NETWORK_CONNECTION ((HRESULT)0x80151000L)
#define XONLINE_E_LOGON_CANNOT_ACCESS_SERVICE ((HRESULT)0x80151001L)
#define XONLINE_E_LOGON_UPDATE_REQUIRED ((HRESULT)0x80151002L)
#define XONLINE_E_LOGON_SERVERS_TOO_BUSY ((HRESULT)0x80151003L)
#define XONLINE_E_LOGON_CONNECTION_LOST ((HRESULT)0x80151004L)
#define XONLINE_E_LOGON_KICKED_BY_DUPLICATE_LOGON ((HRESULT)0x80151005L)
#define XONLINE_E_LOGON_INVALID_USER ((HRESULT)0x80151006L)
#define XONLINE_E_LOGON_USER_ACCOUNT_REQUIRES_MANAGEMENT ((HRESULT)0x80151007L)
#define XONLINETASK_S_RUNNING ((HRESULT)0x00150000L)
#define XONLINETASK_S_RUNNING_IDLE ((HRESULT)0x00150001L)
#define XONLINETASK_S_SUCCESS ((HRESULT)0x00150002L)
#define XONLINETASK_S_RESULTS_AVAIL ((HRESULT)0x00150003L)
/* the platform layer's choice: what the offline stubs return */
#define XONLINE_E_NOT_AVAILABLE_OFFLINE XONLINE_E_LOGON_NO_NETWORK_CONNECTION

/* the downloader's launch data carries the logon state (moved here from
   xapi.h because it needs XONLINE_LOGON_STATE) */
typedef struct _LD_DOWNLOADER {
	DWORD dwReason;
	DWORD dwContext;
	DWORD dwParameter1;
	DWORD dwParameter2;
	XONLINE_LOGON_STATE LogonState;
} LD_DOWNLOADER, *PLD_DOWNLOADER;

/* ---------- matchmaking, stats, messages, teams, arbitration */
typedef struct _XONLINE_ATTRIBUTE {
	DWORD dwAttributeID;
	BOOL fChanged;
	union {
		struct { ULONGLONG qwValue; } integer;
		struct { LPWSTR lpValue; } string;
		struct { PVOID pvValue; DWORD dwLength; } blob;
	} info;
} XONLINE_ATTRIBUTE, *PXONLINE_ATTRIBUTE;
typedef struct _XONLINE_ATTRIBUTE_SPEC { DWORD type; DWORD length; } XONLINE_ATTRIBUTE_SPEC, *PXONLINE_ATTRIBUTE_SPEC;
#define X_ATTRIBUTE_DATATYPE_MASK 0x00F00000
#define X_ATTRIBUTE_DATATYPE_INTEGER 0x00000000
#define X_ATTRIBUTE_DATATYPE_STRING 0x00100000
#define X_ATTRIBUTE_DATATYPE_BLOB 0x00200000
typedef struct _XONLINE_MATCH_SEARCHRESULT {
	DWORD dwReserved;
	XNKID SessionID;
	XNADDR HostAddress;
	XNKEY KeyExchangeKey;
	DWORD dwPublicOpen;
	DWORD dwPrivateOpen;
	DWORD dwPublicFilled;
	DWORD dwPrivateFilled;
	DWORD dwNumAttributes;
} XONLINE_MATCH_SEARCHRESULT, *PXONLINE_MATCH_SEARCHRESULT;
typedef struct _XONLINE_STAT { WORD wID; BYTE type; union { ULONGLONG lValue; LONG lValue32; float fValue; double dValue; LPCWSTR pwszValue; }; } XONLINE_STAT, *PXONLINE_STAT;
typedef struct _XONLINE_STAT_SPEC { XUID xuidUser; DWORD dwLeaderBoardID; DWORD dwNumStats; PXONLINE_STAT pStats; } XONLINE_STAT_SPEC, *PXONLINE_STAT_SPEC;
typedef struct _XONLINE_STAT_PROC { WORD wProcedureID; union { struct { XUID xuid; DWORD dwLeaderBoardID; } Update; BYTE Reserved[0x10]; }; WORD wNumParams; void *rgParams; } XONLINE_STAT_PROC, *PXONLINE_STAT_PROC;
typedef struct _XONLINE_STAT_ATTACHMENT_REFERENCE { XUID xuidUser; DWORD dwLeaderBoardID; ULONGLONG qwAttachmentID; } XONLINE_STAT_ATTACHMENT_REFERENCE, *PXONLINE_STAT_ATTACHMENT_REFERENCE;
typedef struct _XONLINE_ARB_ID { ULONGLONG qwRoundID; XNKID SessionID; } XONLINE_ARB_ID, *PXONLINE_ARB_ID;
typedef struct _XONLINE_MSG_SUMMARY {
	XUID xuidSender;
	FILETIME ftSentTime;
	DWORD dwMessageID;
	DWORD dwMessageFlags;
	DWORD dwSenderTitleID;
	WORD wExpireMinutes;
	WORD cbDetails;
	BYTE bMessageType;
	CHAR szSenderName[XONLINE_GAMERTAG_SIZE];
} XONLINE_MSG_SUMMARY, *PXONLINE_MSG_SUMMARY;
#define XONLINE_MSG_FLAG_READ 0x00000004
#define XONLINE_MSG_FLAG_SENDER_IS_FRIEND 0x00000040
#define XONLINE_TEAM_NAME_SIZE 16
#define XONLINE_TEAM_DESCRIPTION_SIZE 256
#define XONLINE_TEAM_MOTTO_SIZE 256
#define XONLINE_TEAM_URL_SIZE 256
typedef struct _XONLINE_TEAM_PROPERTIES {
	WCHAR wszTeamName[XONLINE_TEAM_NAME_SIZE];
	WCHAR wszDescription[XONLINE_TEAM_DESCRIPTION_SIZE];
	WCHAR wszMotto[XONLINE_TEAM_MOTTO_SIZE];
	WCHAR wszURL[XONLINE_TEAM_URL_SIZE];
	DWORD TeamDataSize;
	BYTE TeamData[100];
} XONLINE_TEAM_PROPERTIES, *PXONLINE_TEAM_PROPERTIES;
typedef struct _XONLINE_TEAM {
	XUID xuidTeam;
	XONLINE_TEAM_PROPERTIES TeamProperties;
	DWORD dwMemberCount;
	FILETIME ftCreated;
	BYTE reserved[2];
} XONLINE_TEAM, *PXONLINE_TEAM; /* 0x6a2 bytes */
typedef struct _XONLINE_TEAM_MEMBER_PROPERTIES { DWORD dwPrivileges; DWORD TeamMemberDataSize; BYTE TeamMemberData[100]; } XONLINE_TEAM_MEMBER_PROPERTIES, *PXONLINE_TEAM_MEMBER_PROPERTIES;
typedef struct _XONLINE_TEAM_MEMBER {
	XUID xuidTeamMember;
	CHAR szGamertag[XONLINE_GAMERTAG_SIZE];
	XONLINE_TEAM_MEMBER_PROPERTIES TeamMemberProperties;
	FILETIME ftJoined;
	BYTE reserved[2];
} XONLINE_TEAM_MEMBER, *PXONLINE_TEAM_MEMBER; /* 146 bytes */

#pragma pack(pop)

/* ---------- functions: offline stubs (see the top of this file) */
#define H2_XONLINE_FUNCTIONS(X) \
	X(HRESULT, XOnlineStartup) X(HRESULT, XOnlineCleanup) X(HRESULT, XOnlineTaskContinue) X(HRESULT, XOnlineTaskClose) \
	X(HRESULT, XOnlineLogon) X(HRESULT, XOnlineLogonTaskGetResults) X(HRESULT, XOnlineChangeLogonUsers) \
	X(HRESULT, XOnlineChangeLogonUsersTaskGetResults) X(PXONLINE_USER, XOnlineGetLogonUsers) X(HRESULT, XOnlineGetUsers) \
	X(HRESULT, XOnlineGetServiceInfo) X(HRESULT, XOnlineSaveLogonState) X(BOOL, XOnlineAreUsersIdentical) \
	X(DWORD, XOnlineIsUserGuest) X(DWORD, XOnlineUserGuestNumber) X(BOOL, XOnlineTitleIdIsSameTitle) X(DWORD, XOnlineGetNatType) \
	X(BOOL, XOnlineGetNotificationEx) X(HRESULT, XOnlineNotificationSetState) X(HRESULT, XOnlineFeedbackSend) \
	X(HRESULT, XOnlineFriendsStartup) X(HRESULT, XOnlineFriendsEnumerate) X(HRESULT, XOnlineFriendsEnumerateFinish) \
	X(DWORD, XOnlineFriendsGetLatest) X(HRESULT, XOnlineFriendsRemove) X(HRESULT, XOnlineFriendsRequestEx) \
	X(HRESULT, XOnlineFriendsRequestByNameEx) X(HRESULT, XOnlineFriendsAnswerRequest) X(HRESULT, XOnlineFriendsGameInvite) \
	X(HRESULT, XOnlineFriendsAnswerGameInvite) X(HRESULT, XOnlineFriendsGetAcceptedGameInvite) X(HRESULT, XOnlineFriendsJoinGame) \
	X(HRESULT, XOnlineFriendsGetTitleName) X(HRESULT, XOnlineGameInviteSend) X(HRESULT, XOnlineGameInviteAnswer) \
	X(HRESULT, XOnlineMutelistStartup) X(HRESULT, XOnlineMutelistGet) X(HRESULT, XOnlineMutelistAdd) X(HRESULT, XOnlineMutelistRemove) \
	X(HRESULT, XOnlinePresenceInit) X(HRESULT, XOnlinePresenceAdd) X(HRESULT, XOnlinePresenceSubmit) X(HRESULT, XOnlinePresenceClear) \
	X(HRESULT, XOnlinePresenceGetLatest) X(HRESULT, XOnlineMatchSearch) X(HRESULT, XOnlineMatchSearchGetResults) \
	X(HRESULT, XOnlineMatchSearchParse) X(DWORD, XOnlineMatchSearchResultsLen) X(HRESULT, XOnlineMatchSessionCreate) \
	X(HRESULT, XOnlineMatchSessionUpdate) X(HRESULT, XOnlineMatchSessionDelete) X(HRESULT, XOnlineMatchSessionFindFromID) \
	X(HRESULT, XOnlineMatchSessionGetInfo) X(HRESULT, XOnlineMessageCreate) X(HRESULT, XOnlineMessageDestroy) \
	X(HRESULT, XOnlineMessageSetProperty) X(HRESULT, XOnlineMessageSend) X(HRESULT, XOnlineMessageEnumerate) \
	X(HRESULT, XOnlineMessageDetails) X(HRESULT, XOnlineMessageDetailsGetResultsProperty) X(HRESULT, XOnlineMessageDelete) \
	X(HRESULT, XOnlineMessageDownloadAttachmentToMemory) X(HRESULT, XOnlineMessageDownloadAttachmentToMemoryGetResults) \
	X(HRESULT, XOnlineStatRead) X(HRESULT, XOnlineStatReadGetResult) X(HRESULT, XOnlineStatWrite) X(HRESULT, XOnlineStatWriteGetResult) \
	\
	X(HRESULT, XOnlineStorageCreateServerPath) X(HRESULT, XOnlineStorageDownload) X(HRESULT, XOnlineStorageDownloadToMemory) \
	X(HRESULT, XOnlineStorageDownloadToMemoryGetResults) X(HRESULT, XOnlineStorageUploadByServerPath) \
	X(HRESULT, XOnlineStorageUploadFromMemory) X(HRESULT, XOnlineOfferingIsNewContentAvailable) \
	X(HRESULT, XOnlineArbitrationCreateRoundID) X(HRESULT, XOnlineArbitrationRegister) X(HRESULT, XOnlineArbitrationReport) \
	X(HRESULT, XOnlineArbitrationExtendRound) X(HRESULT, XOnlineTeamCreate) X(HRESULT, XOnlineTeamDelete) \
	X(HRESULT, XOnlineTeamEnumerateByUserXUID) X(HRESULT, XOnlineTeamEnumerateGetResults) X(HRESULT, XOnlineTeamGetDetails) \
	X(HRESULT, XOnlineTeamMemberAnswerRecruit) X(HRESULT, XOnlineTeamMemberGetDetails) X(HRESULT, XOnlineTeamMemberRecruit) \
	X(HRESULT, XOnlineTeamMemberRecruitByName) X(HRESULT, XOnlineTeamMemberRemove) X(HRESULT, XOnlineTeamMembersEnumerate) \
	X(HRESULT, XOnlineTeamMembersEnumerateGetResults) X(HRESULT, XOnlineTeamMemberSetProperties)
#define H2_DECLARE_VARIADIC(type, name) type name(...);
#ifdef __cplusplus
H2_XONLINE_FUNCTIONS(H2_DECLARE_VARIADIC)
#endif

/* ---------- voice (XHV) */
typedef DWORD XHV_PROCESSING_MODE;
typedef struct _XHV_VOICE_MASK {
	float fSpecEnergyWeight;
	float fPitchScale;
	float fWhisperValue;
	float fRoboticValue;
} XHV_VOICE_MASK;
#define XHV_VOICE_MASK_PARAM_DISABLED (-1.0f)
#ifdef __cplusplus
static const XHV_VOICE_MASK XHV_VOICE_MASK_NONE = { XHV_VOICE_MASK_PARAM_DISABLED, XHV_VOICE_MASK_PARAM_DISABLED,
	XHV_VOICE_MASK_PARAM_DISABLED, XHV_VOICE_MASK_PARAM_DISABLED };
static const XHV_VOICE_MASK XHV_VOICE_MASK_ANONYMOUS = { 0.95f, 0.5f, 0.0f, 0.0f };
#endif
typedef enum { XHV_VOICE_COMMUNICATOR_STATUS_INSERTED = 0, XHV_VOICE_COMMUNICATOR_STATUS_REMOVED = 1 } XHV_VOICE_COMMUNICATOR_STATUS;
typedef enum { XHV_LOCAL_TALKER_STATUS_DEFAULT = 0 } XHV_LOCAL_TALKER_STATUS_ENUM;
typedef struct _XHV_LOCAL_TALKER_STATUS { XHV_VOICE_COMMUNICATOR_STATUS communicatorStatus; DWORD dwFlags; } XHV_LOCAL_TALKER_STATUS;
typedef struct _XHV_SR_ITEM { DWORD dwItem; } XHV_SR_ITEM; /* opaque here */
typedef struct _XHV_RUNTIME_PARAMS {
	DWORD dwMaxRemoteTalkers;
	DWORD dwMaxLocalTalkers;
	DWORD dwMaxCompressedBuffers;
	DWORD dwFlags;
	struct _DSEFFECTIMAGEDESC *pEffectImageDesc;
	DWORD dwEffectsStartIndex;
	DWORD dwOutOfSyncThreshold;
	BOOL bCustomVADProvided;
	BOOL bHeadphoneAlwaysOn;
	DWORD dwReserved;
} XHV_RUNTIME_PARAMS, *PXHV_RUNTIME_PARAMS;
#ifdef __cplusplus
typedef LONG XHV_PLAYBACK_PRIORITY;
#define XHV_PLAYBACK_PRIORITY_MAX 0
#define XHV_PLAYBACK_PRIORITY_MIN 0xFFFF
#define XHV_PLAYBACK_PRIORITY_NEVER ((XHV_PLAYBACK_PRIORITY)-1)
/* the title's callback interface the voice engine calls */
struct ITitleXHV
{
	STDMETHOD(LocalChatDataReady)(DWORD port, DWORD size, VOID *data) PURE;
	STDMETHOD(CommunicatorStatusUpdate)(DWORD port, XHV_VOICE_COMMUNICATOR_STATUS status) PURE;
	STDMETHOD(SpeechRecognized)(DWORD port, XHV_SR_ITEM *items, DWORD item_count) PURE;
	STDMETHOD(VoiceMailDataReady)(DWORD port, DWORD duration, DWORD size) PURE;
	STDMETHOD(VoiceMailStopped)(DWORD port) PURE;
	STDMETHOD(MicrophoneRawDataReady)(DWORD port, DWORD size, VOID *data, BOOL *voice_detected) PURE;
};
/* the voice engine: the methods the game calls. The native port creates
   none (XHVEngineCreate fails offline), so nothing implements them yet. */
struct XHVEngine
{
	STDMETHOD_(ULONG, AddRef)() PURE;
	STDMETHOD_(ULONG, Release)() PURE;
	STDMETHOD(EnableProcessingMode)(XHV_PROCESSING_MODE mode) PURE;
	STDMETHOD(SetCallbackInterface)(ITitleXHV *callbacks) PURE;
	STDMETHOD(SetMaxPlaybackStreamsCount)(DWORD count) PURE;
	STDMETHOD(RegisterLocalTalker)(DWORD port) PURE;
	STDMETHOD(UnregisterLocalTalker)(DWORD port) PURE;
	STDMETHOD(RegisterRemoteTalker)(XUID xuid) PURE;
	STDMETHOD(UnregisterRemoteTalker)(XUID xuid) PURE;
	STDMETHOD(GetRemoteTalkers)(PDWORD count, PXUID talkers) PURE;
	STDMETHOD(SetProcessingMode)(DWORD port, XHV_PROCESSING_MODE mode) PURE;
	STDMETHOD(GetLocalTalkerStatus)(DWORD port, XHV_LOCAL_TALKER_STATUS *status) PURE;
	STDMETHOD_(BOOL, IsTalking)(XUID xuid) PURE;
	STDMETHOD(SetVoiceMask)(DWORD port, const XHV_VOICE_MASK *mask) PURE;
	STDMETHOD(SetMixBinMapping)(XUID xuid, DWORD port, const struct _DSMIXBINS *bins) PURE;
	STDMETHOD(SetPlaybackPriority)(XUID xuid, DWORD port, XHV_PLAYBACK_PRIORITY priority) PURE;
	STDMETHOD(VoiceMailPlay)(DWORD port, DWORD size, const BYTE *data, BOOL force) PURE;
	STDMETHOD(VoiceMailRecord)(DWORD port, DWORD maximum_time, DWORD size, PBYTE buffer) PURE;
	STDMETHOD(VoiceMailStop)(DWORD port) PURE;
	STDMETHOD(SubmitIncomingVoicePacket)(XUID xuid, VOID *data, DWORD size) PURE;
	STDMETHOD(DoWork)() PURE;
};
typedef XHVEngine *PXHVENGINE, *LPXHVENGINE;
HRESULT XHVEngineCreate(...);
#endif

#ifdef __cplusplus
}
#endif

#endif
