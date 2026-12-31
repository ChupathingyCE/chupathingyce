# API

<!-- Made from the public /v2 spec by the site's contract/api_page.py --markdown. Don't edit by hand. -->

The version to build on is **v2**. Every new route and shape lives there, one service at a time under `/v2/<service>`.
**v1** is frozen and still works; its page is [stats.chupathingy.org/api](https://stats.chupathingy.org/api).
Download the spec: [openapi-v2.json](https://stats.chupathingy.org/static/openapi-v2.json) (OpenAPI 3.1).

## Basics

- Base URL: `https://stats.chupathingy.org`. `GET /v2/services` lists each service, its version and its base address.
- No account needed for the public reads. Anything signed in sends `Authorization: Delta <token>` (a device's, from `POST /v2/identity/tokens`), `Authorization: Bearer <token>` (a linked dedicated server's, from `POST /v2/control/tokens`) or the site's session cookie, which also sends `X-Halo: 1` on every write. A token carries scopes; a route says which one it needs.
- Answers are JSON. A list is a page, `{"items": [...], "next": "..."}`: send `next` back as `cursor`. `limit` (1 to 200, 50 by default) sets its size.
- A write that can be retried takes `Idempotency-Key` (up to 64 characters): the same key again within 24 hours gets the first answer, with `Idempotent-Replay: true`.
- Errors are `{"error": {"code", "message", "details"}}`, with the code in the `Delta-Error` header too. `429 slow_down` and `503 busy` carry `Retry-After`. Every answer carries `RateLimit-Policy` and `RateLimit`: reads are 240 a minute, writes 120.
- No CORS headers, so a web page on another site can't call it from the browser. Call it from a server, a bot or a game.
- New fields can appear in an answer inside `/v2`; read the ones you know and ignore the rest.

## Services

The directory: every service, its version and its base address.

| Route | What | Needs |
|---|---|---|
| `GET /v2/services` | Every service, its version, base address and status | Anyone |
| `GET /v2/services/retirements` | The /v1 paths with a retirement date, and the date | Anyone |

## Identity

Device keys, certificates, tokens and device codes.

| Route | What | Needs |
|---|---|---|
| `POST /v2/identity/nonces` | A one-use nonce to sign | Anyone |
| `POST /v2/identity/devices` | Enroll a device key (signed with a nonce) | Anyone |
| `POST /v2/identity/tokens` | A device token for a signed nonce | Anyone |
| `POST /v2/identity/certificates` | A renewed device certificate for a signed nonce | Anyone |
| `GET /v2/identity/revoked` | The signed list of revoked devices | Anyone |
| `POST /v2/identity/device-codes` | Start a device code (Link a device) | Anyone |
| `GET /v2/identity/device-codes/{poll_token}` | A device code's state | Anyone |
| `POST /v2/identity/device-codes/{code}/approve` | Approve a code from another device | Signed in: devices |
| `GET /v2/identity/device-codes/{code}/approve` | How the code entered here is going | Signed in: devices |
| `POST /v2/identity/device-codes/{code}/confirm` | The new device's yes or no (signed with a nonce) | Anyone |
| `GET /v2/identity/me` | This device's profile, handle and display name | Signed in: profile |
| `GET /v2/identity/me/devices` | The account's devices | Signed in: devices |
| `DELETE /v2/identity/me/devices/{device_id}` | Revoke another device | Signed in: devices |
| `GET /v2/identity/me/sessions` | Where the account is signed in | Signed in: devices |
| `DELETE /v2/identity/me/sessions/{session_id}` | Sign one of them out | Signed in: devices |
| `POST /v2/identity/me/signout` | Sign this device out (signed with a nonce) | Anyone |
| `GET /v2/identity/profiles/{account_id}` | A public profile: handle, display name, looks | Anyone |
| `GET /v2/identity/me/discord` | The profile's Discord link (a password session) | Signed in: devices |
| `PATCH /v2/identity/me/discord` | Show the Discord link on the public page, or not | Signed in: devices |
| `DELETE /v2/identity/me/discord` | Unlink Discord | Signed in: devices |
| `POST /v2/identity/me/discord/start` | Start linking Discord: its sign-in address | Signed in: devices |
| `POST /v2/identity/me/discord/finish` | Finish linking Discord (the site's callback) | Signed in: devices |
| `GET /v2/identity/me/github` | The profile's GitHub link (a password session) | Signed in: devices |
| `PATCH /v2/identity/me/github` | Show the GitHub link on the public page, or not | Signed in: devices |
| `DELETE /v2/identity/me/github` | Unlink GitHub | Signed in: devices |
| `POST /v2/identity/me/github/start` | Start linking GitHub: its sign-in address | Signed in: devices |
| `POST /v2/identity/me/github/finish` | Finish linking GitHub (the site's callback) | Signed in: devices |

## Presence

Who is online and what they're playing.

| Route | What | Needs |
|---|---|---|
| `PUT /v2/presence/me` | What this device is doing now | Signed in: play |
| `GET /v2/presence/friends` | Friends' presence, as each one's privacy allows | Signed in: social |

## Sessions

The game list: hosted games and dedicated servers.

| Route | What | Needs |
|---|---|---|
| `GET /v2/sessions/games` | Listed games, filtered by title, mode and joinable | Anyone |
| `POST /v2/sessions/games` | List or refresh a hosted game | Signed in: play, server:announce |
| `DELETE /v2/sessions/games/{invite}` | Take a hosted game off the list | Signed in: play, server:announce |
| `GET /v2/sessions/servers` | Dedicated servers and their state | Anyone |
| `GET /v2/sessions/servers/{server_id}` | One dedicated server | Anyone |

## Matchmaking

Playlists, hoppers and match tickets.

| Route | What | Needs |
|---|---|---|
| `GET /v2/matchmaking/playlists` | A title's playlists and hoppers | Anyone |
| `GET /v2/matchmaking/playlists/{playlist}/maps` | A playlist's signed map set | Anyone |
| `GET /v2/matchmaking/playlists/{playlist}/maps.sig` | Its signature | Anyone |
| `POST /v2/matchmaking/tickets` | Join a hopper: a ticket | Signed in: play |
| `GET /v2/matchmaking/tickets/{ticket}` | A ticket's state and its match | Signed in: play |
| `DELETE /v2/matchmaking/tickets/{ticket}` | Leave the hopper | Signed in: play |

## Stats

Carnage reports, events, service records and leaderboards.

| Route | What | Needs |
|---|---|---|
| `POST /v2/stats/reports` | A game's carnage report | Signed in: stats, server:report |
| `POST /v2/stats/reports/{report_id}/claims` | Claim a line of a report | Signed in: stats |
| `POST /v2/stats/events` | A batch of a game's events | Signed in: stats, server:report |
| `GET /v2/stats/matches/{match_id}` | One match, with its carnage report | Anyone |
| `GET /v2/stats/players/{account_id}` | A service record, per title | Anyone |
| `GET /v2/stats/players/{account_id}/matches` | A player's matches | Anyone |
| `GET /v2/stats/leaderboards/{title}` | A title's leaderboards, by time, playlist, game type and map | Anyone |

## Files

Signed game files per title and language.

| Route | What | Needs |
|---|---|---|
| `GET /v2/files/{title}/{language}/manifest` | The signed manifest of a title's game files | Anyone |
| `GET /v2/files/{title}/{language}/manifest.sig` | Its signature | Anyone |
| `GET /v2/files/{title}/{language}/{name}` | One game file, as the manifest hashes it | Anyone |

## Content

Map sets, maps and Workshop items.

| Route | What | Needs |
|---|---|---|
| `GET /v2/content/sets` | A title's map sets | Anyone |
| `GET /v2/content/maps/{map}` | A map: names, art, bounds | Anyone |
| `GET /v2/content/workshop/{item}` | An MCC Workshop item | Anyone |

## Social

Friends, blocks, invites, parties, clans and messages.

| Route | What | Needs |
|---|---|---|
| `GET /v2/social/friends` | Friends, requests and blocks | Signed in: social |
| `POST /v2/social/friends` | Ask, accept or decline a friend | Signed in: social |
| `DELETE /v2/social/friends/{handle}` | Remove a friend | Signed in: social |
| `POST /v2/social/blocks` | Block a player | Signed in: social |
| `DELETE /v2/social/blocks/{handle}` | Unblock a player | Signed in: social |
| `GET /v2/social/invites` | Invites waiting | Signed in: social |
| `POST /v2/social/invites` | Invite a friend to this game | Signed in: social |
| `POST /v2/social/invites/{invite_id}/answer` | Accept or decline an invite | Signed in: social |
| `POST /v2/social/joins` | Join a friend's game | Signed in: social |
| `GET /v2/social/party` | This device's party | Signed in: social |
| `POST /v2/social/party/members` | Invite to or join a party | Signed in: social |
| `DELETE /v2/social/party/members/{handle}` | Leave or remove from a party | Signed in: social |
| `GET /v2/social/messages` | Messages | Signed in: social |
| `POST /v2/social/messages/{message_id}/read` | Mark a message read | Signed in: social |
| `GET /v2/social/clans/{tag}` | A clan | Anyone |
| `POST /v2/social/clans` | Create a clan | Signed in: social |
| `POST /v2/social/party/lead` | Hand the party's lead to another member | Signed in: social |
| `POST /v2/social/party/rule` | Say who can join the party | Signed in: social |
| `POST /v2/social/party/code` | A new party code | Signed in: social |
| `POST /v2/social/party/go` | Take the party to a game | Signed in: social |
| `POST /v2/social/messages/{message_id}/answer` | Accept or decline a message: a friend request, a game, party or clan invite | Signed in: social |
| `POST /v2/social/clans/{tag}/invites` | Invite a player to the caller's clan | Signed in: social |
| `DELETE /v2/social/clans/{tag}/invites/{handle}` | Take a clan invite back | Signed in: social |
| `POST /v2/social/clans/{tag}/invites/answer` | Accept or decline a clan's invite | Signed in: social |
| `POST /v2/social/clans/{tag}/members/{handle}/rank` | Set a clan member's rank | Signed in: social |
| `DELETE /v2/social/clans/{tag}/members/{handle}` | Leave a clan, or remove a member | Signed in: social |

## Moderation

Standing, bans, appeals and badge revocations.

| Route | What | Needs |
|---|---|---|
| `GET /v2/moderation/standing` | This device's standing: bans that apply to it | Signed in: play |
| `POST /v2/moderation/appeals` | Appeal a ban | Signed in: profile |
| `POST /v2/moderation/reports` | Report a player, or a message they sent | Signed in: play |
| `GET /v2/moderation/badges/revoked` | The signed list of revoked server badges | Anyone |

## Ratings

Ranks per title and playlist.

| Route | What | Needs |
|---|---|---|
| `GET /v2/ratings/players/{account_id}` | A player's ranks per title and playlist | Anyone |
| `GET /v2/ratings/players/{account_id}/history` | A player's rank changes, newest first | Anyone |
| `GET /v2/ratings/models` | Every title's rank model and its tables | Anyone |

## Achievements

Achievements and badges.

| Route | What | Needs |
|---|---|---|
| `GET /v2/achievements/players/{account_id}` | A player's achievements and badges | Anyone |

## Fileshare

A profile's shared files.

| Route | What | Needs |
|---|---|---|
| `GET /v2/fileshare/players/{account_id}/files` | A profile's shared files | Anyone |
| `POST /v2/fileshare/files` | Share a file: its slot, and an upload ticket | Signed in: files:write |
| `GET /v2/fileshare/files` | Every shared file, narrowed and in an order | Anyone |
| `GET /v2/fileshare/picks` | A week's staff picks, and the weeks that have any | Anyone |
| `GET /v2/fileshare/me` | My slots, space and files | Signed in: files:write, profile |
| `GET /v2/fileshare/files/{file_id}` | A shared file's record | Anyone |
| `DELETE /v2/fileshare/files/{file_id}` | Delete my file | Signed in: files:write, profile |
| `PUT /v2/fileshare/files/{file_id}/data` | A file's bytes, with its upload ticket | Anyone |
| `GET /v2/fileshare/files/{file_id}/data` | A shared file's bytes | Anyone |
| `POST /v2/fileshare/files/{file_id}/reports` | Report a file | Signed in: play, profile |
| `PUT /v2/fileshare/files/{file_id}/vote` | Like a file, or not | Signed in: play, profile |
| `POST /v2/fileshare/files/{file_id}/copy` | Copy a shared file into your own share | Signed in: files:write |
| `PUT /v2/fileshare/me/featured` | Choose the screenshot that heads your record | Signed in: files:write, profile |

## Control

Dedicated servers linked to a profile.

| Route | What | Needs |
|---|---|---|
| `POST /v2/control/links` | A dedicated server starts its link | Anyone |
| `GET /v2/control/links/{token}` | A link's state | Anyone |
| `POST /v2/control/tokens` | A linked server's bearer token, for a signed request | Anyone |
| `POST /v2/control/polls` | A linked server's poll: results in, commands out | Signed in: server:control |
