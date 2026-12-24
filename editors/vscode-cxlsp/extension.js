// SPDX-License-Identifier: Apache-2.0
'use strict';
const vscode = require('vscode');
const {LanguageClient, TransportKind} = require('vscode-languageclient/node');
let client;
let restarting = Promise.resolve();

async function start(context) {
    const folder = vscode.workspace.workspaceFolders && vscode.workspace.workspaceFolders[0];
    const settings = vscode.workspace.getConfiguration('cxlsp', folder && folder.uri);
    const standalone = settings.get('launcher', 'cx') === 'standalone';
    const command = settings.get('command', '') || (standalone ? 'cxlsp' : 'cx');
    const args = standalone ? ['--stdio'] : ['lsp', '--provider', settings.get('provider', 'cxlsp')];
    if (folder) args.push('--root', folder.uri.fsPath);
    const facts = settings.get('facts', '');
    if (facts) args.push('--facts', facts);
    const watcher = vscode.workspace.createFileSystemWatcher('**/{cx.toml,compile_commands.json,*.cxmap.json}');
    const next = new LanguageClient('cxlsp', 'CXLSP', {
        command, args, transport: TransportKind.stdio,
        options: {cwd: folder ? folder.uri.fsPath : undefined, shell: false}
    }, {
        documentSelector: ['c', 'cpp', 'cpp2', 'toml'].flatMap(language => [
            {scheme: 'file', language}, {scheme: 'untitled', language}
        ]),
        workspaceFolder: folder,
        initializationOptions: {cxlsp: {
            target: settings.get('target', ''), profile: settings.get('profile', 'debug'),
            lint: settings.get('lint', true)
        }},
        synchronize: {configurationSection: 'cxlsp', fileEvents: watcher}
    });
    client = next;
    context.subscriptions.push(watcher);
    await next.start();
}
function restart(context) {
    restarting = restarting.then(async () => {
        if (client) { const previous = client; client = undefined; await previous.stop(); }
        await start(context);
    }).catch(error => vscode.window.showErrorMessage(`CXLSP could not start: ${error.message || error}`));
    return restarting;
}
async function activate(context) {
    context.subscriptions.push(vscode.commands.registerCommand('cxlsp.showReferences', async (uri, position, locations) => {
        if (typeof uri !== 'string' || !position || !Array.isArray(locations)) return;
        const at = new vscode.Position(position.line, position.character);
        const targets = locations.filter(item => item && typeof item.uri === 'string' && item.range)
            .map(item => new vscode.Location(vscode.Uri.parse(item.uri), new vscode.Range(
                item.range.start.line, item.range.start.character, item.range.end.line, item.range.end.character)));
        await vscode.commands.executeCommand('editor.action.showReferences', vscode.Uri.parse(uri), at, targets);
    }));
    context.subscriptions.push(vscode.commands.registerCommand('cxlsp.restart', () => restart(context)));
    context.subscriptions.push(vscode.workspace.onDidChangeWorkspaceFolders(() => restart(context)));
    context.subscriptions.push(vscode.workspace.onDidChangeConfiguration(event => {
        if (['launcher', 'command', 'provider', 'facts'].some(key => event.affectsConfiguration(`cxlsp.${key}`))) restart(context);
    }));
    await restart(context);
}
async function deactivate() {
    await restarting;
    if (client) { const previous = client; client = undefined; await previous.stop(); }
}
module.exports = {activate, deactivate};
