<p align="center"><img src="assets/icon.png" width="104" alt="Vagalume do Lumim TV"></p>
<h1 align="center">Lumim TV</h1>
<p align="center">TV ao vivo na televisão e no Windows, com a mesma navegação da Home.</p>
<p align="center"><a href="https://github.com/Sllinter/Lumim-TV/releases/latest"><strong>Baixar para TV e Windows</strong></a> &nbsp; · &nbsp; <a href="docs/privacy.md">Privacidade</a> &nbsp; · &nbsp; <a href="https://github.com/Sllinter/Lumim-TV/issues">Relatar um problema</a></p>

![TV ao vivo com categorias, canais e programação](docs/channels.png)

## Qual arquivo baixar?

| Plataforma | Arquivo e instalação |
| --- | --- |
| LG webOS 3+ | [IPK](https://github.com/Sllinter/Lumim-TV/releases/download/v3.3.19/io.github.sllinter.lumimtv_3.3.19_arm.ipk) para o modo desenvolvedor ou use o Homebrew Channel |
| Android TV e Google TV, Android 7+ | [APK universal](https://github.com/Sllinter/Lumim-TV/releases/download/v3.3.19/io.github.sllinter.lumimtv_3.3.19_android.apk) para ARM de 32 ou 64 bits |
| Android TV com sistema de 64 bits | [APK ARM64](https://github.com/Sllinter/Lumim-TV/releases/download/v3.3.19/io.github.sllinter.lumimtv_3.3.19_android-arm64.apk) |
| Fire TV com Fire OS 6+ ou TV box de 32 bits | [APK ARMv7](https://github.com/Sllinter/Lumim-TV/releases/download/v3.3.19/io.github.sllinter.lumimtv_3.3.19_android-armv7.apk). Aparelhos com Vega OS não instalam APKs |
| Samsung Tizen 4+ · experimental | [TPK](https://github.com/Sllinter/Lumim-TV/releases/download/v3.3.19/io.github.sllinter.lumimtv_3.3.19_tizen-beta.tpk) para o [Apps2Samsung](https://github.com/Apps2Samsung/Apps2Samsung) em modo desenvolvedor |
| Apple TV com tvOS 15+ | [IPA](https://github.com/Sllinter/Lumim-TV/releases/download/v3.3.19/io.github.sllinter.lumimtv_3.3.19_tvos.ipa) para assinar com sua conta Apple e instalar por sideload |
| Windows x64 | [Instalador](https://github.com/Sllinter/Lumim-TV/releases/download/v3.3.19/io.github.sllinter.lumimtv_3.3.19_windows_setup.exe) ou [ZIP portátil](https://github.com/Sllinter/Lumim-TV/releases/download/v3.3.19/io.github.sllinter.lumimtv_3.3.19_windows_portable.zip) |

**LG com Homebrew Channel** — adicione o endereço abaixo como repositório nas configurações do Homebrew Channel e procure Lumim TV.

```text
https://raw.githubusercontent.com/Sllinter/Lumim-TV/main/webos/apps.json
```

## Perfis infantis

1. Abra o perfil da criança. Se a conta Stremio ainda não tiver perfis, crie um em **Configurações → Conta**.
2. Verifique a chave do TMDB em **Configurações → Chaves**. Sem ela, o catálogo infantil fica vazio.
3. Em **Configurações → Conta**, escolha a **Idade máxima do perfil** de 0 a 17 anos. Selecione **Marcar este perfil como infantil** e confirme um PIN de responsável de 4 a 8 dígitos.
4. Dentro do perfil infantil, pressione **Voltar** para trocar de perfil, alterar a idade com **← →** ou desativar a restrição. Confirme a ação com o PIN.

O limite fica salvo por conta e perfil neste aparelho. Configure cada TV separadamente. O PIN do responsável é independente do PIN de entrada. Proteja também a entrada dos perfis adultos se a criança tiver acesso ao seletor na inicialização.

O catálogo usa a classificação regional do TMDB conforme o idioma do app. Em português, considera a classificação brasileira. O limite inclui a idade escolhida. Com 0, aparecem apenas obras livres. Canais ao vivo, obras sem classificação confirmada e classificações conflitantes ficam de fora. As fontes de reprodução continuam sendo as dos seus complementos.

## TV ao vivo no controle remoto

A grade de canais usa a rolagem e as animações da Home. Cada cartão mostra o canal e, quando a fonte oferece programação, o título e o progresso do programa atual.

- Use **← →** para percorrer os canais e **↑ ↓** para mudar de fileira.
- Pressione **↑** na primeira fileira para escolher uma categoria. Confirme com **OK** ou **↓**. Escolha **Todas** para ver as outras fileiras novamente.
- Pressione **OK** em um canal para ver os detalhes e até três horários do guia. Use **← →** para alternar entre **Assistir ao vivo** e a estrela. O botão em foco se expande e mostra a ação. Pressione **OK** para confirmar. **Voltar** retorna à grade.
- Use **Play** na grade para assistir diretamente. Para abrir o guia completo, pressione **↓** nos detalhes ou use o botão azul na grade. O guia também está no menu de segurar **OK**.

Na tela de login, use **↑** para chegar ao seletor e **→** para escolher **Nuvio**. Siga as instruções na TV.

**Atualizações** — o Lumim TV consulta os lançamentos deste GitHub. No Android, o app baixa o APK correspondente ao processador e solicita a instalação. Na LG, a instalação pelo app depende do Homebrew Channel. Na Samsung e na Apple TV, repita o processo de instalação manual. Na Apple TV, esta versão não inclui o motor P2P.

Os pacotes foram verificados em arquivo, sem testes em TVs físicas.

## Primeiros passos no Windows

1. Abra os [lançamentos do Lumim TV](https://github.com/Sllinter/Lumim-TV/releases/latest). Escolha o arquivo que termina em `_windows_setup.exe` para instalar ou extraia o ZIP portátil inteiro e execute `LumimTV.exe`.
2. Entre com sua conta Stremio ou Nuvio e adicione uma playlist M3U ou use um addon com catálogo de TV ao vivo. Se necessário, ative **TV ao vivo** nas configurações de abas.
3. Escolha uma categoria e abra um canal. A programação é fornecida pelo addon ou pelo guia XMLTV configurado para a playlist.

O Lumim TV usa uma pasta própria. Na primeira abertura, configure a conta e as fontes que deseja usar. O app não inclui canais ou assinaturas. As capturas mostram uma playlist fictícia de teste.

## Controle, teclado e mouse

| Ação | Controle | Teclado |
| --- | --- | --- |
| Percorrer canais | Direcional horizontal | ← / → |
| Mudar de fileira | Direcional vertical | ↑ / ↓ |
| Abrir detalhes ou confirmar | OK ou A | Enter |
| Voltar | B | Esc |
| Assistir direto ao canal selecionado | Start | Tecla de reprodução |

![Detalhes do canal com favoritos e três horários do guia](docs/channel.png)

## Atualizações no Windows

O app consulta os lançamentos públicos deste repositório. Na versão instalada, o atualizador verifica o SHA-256 do instalador antes de executá-lo. A versão portátil abre a página de download. A consulta automática pode ser desativada em **Configurações → Sobre**.

O instalador do Windows não tem assinatura digital. Serviços opcionais como TMDB e Trakt podem precisar de configuração própria.

## Desenvolvimento

Fork independente do [Better Stremio Origin 3.3.15](https://github.com/betterstremio/origin/tree/v3.3.15), sob a [GPL-3.0](LICENSE). O [README original](UPSTREAM.md) descreve o projeto de origem. Os pacotes mantidos aqui são para TVs e Windows x64.

Configure o segredo de Actions `LUMIM_NUVIO` com as linhas de configuração pública do cliente Nuvio no formato de `keys.env`. Os dois fluxos verificam a configuração antes de compilar. Nunca inclua chaves administrativas.

Use **Actions → Lumim TV Windows → Run workflow** com as opções padrão para compilar a partir dos fontes. O fluxo executa os testes do atualizador, gera os pacotes e os salva nos artefatos da execução. Para uma nova versão, aumente o número em `VERSION` no formato `X.Y.Z`, compile e publique os arquivos sem renomeá-los em uma release estável com a tag `vX.Y.Z`. O instalador precisa se chamar `io.github.sllinter.lumimtv_X.Y.Z_windows_setup.exe`.


Para TVs, execute **Actions → Lumim TV packages**. Os APKs gerados no servidor têm um certificado temporário. Antes de publicar, use `tools/android/sign-lumim.ps1` na máquina de assinatura para aplicar o certificado de lançamento. O script verifica a impressão digital pública antes da distribuição. Depois de publicar o IPK, execute `python tools/lumim-feed.py` e envie a pasta `webos` ao GitHub para atualizar o catálogo da LG.
