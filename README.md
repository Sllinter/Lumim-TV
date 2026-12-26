<p align="center"><img src="assets/icon.png" width="104" alt="Vagalume do Lumim TV"></p>
<h1 align="center">Lumim TV</h1>
<p align="center">TV ao vivo no Windows, com os canais e a programação lado a lado.</p>
<p align="center"><a href="https://github.com/Sllinter/Lumim-TV/releases/latest"><strong>Baixar para Windows x64</strong></a> &nbsp; · &nbsp; <a href="docs/privacy.md">Privacidade</a> &nbsp; · &nbsp; <a href="https://github.com/Sllinter/Lumim-TV/issues">Relatar um problema</a></p>

![TV ao vivo com categorias, canais e programação](docs/channels.png)

## Primeiros passos

1. Abra os [lançamentos do Lumim TV](https://github.com/Sllinter/Lumim-TV/releases/latest). Escolha o arquivo que termina em `_windows_setup.exe` para instalar ou extraia o ZIP portátil inteiro e execute `LumimTV.exe`.
2. Entre com sua conta Stremio e adicione uma playlist M3U ou use um addon com catálogo de TV ao vivo. Se necessário, ative **TV ao vivo** nas configurações de abas.
3. Escolha uma categoria e abra um canal. A programação é fornecida pelo addon ou pelo guia XMLTV configurado para a playlist.

O Lumim TV usa uma pasta própria. Na primeira abertura, configure a conta e as fontes que deseja usar. O app não inclui canais ou assinaturas. As capturas mostram uma playlist fictícia de teste.

## Controle, teclado e mouse

| Ação | Controle | Teclado |
| --- | --- | --- |
| Percorrer canais | Direcional horizontal | ← / → |
| Mudar de fileira | Direcional vertical | ↑ / ↓ |
| Abrir detalhes ou confirmar | A | Enter |
| Voltar | B | Esc |
| Assistir direto ao canal selecionado | Start | Tecla de reprodução |

Clique em um canal para ver os horários, iniciar a reprodução ou marcar o canal como favorito. Nos detalhes, pressione **↓** para abrir o guia completo.

![Detalhes de um canal com opções de reprodução, favoritos e guia](docs/channel.png)

## Atualizações

O app consulta os lançamentos públicos deste repositório. Na versão instalada, o atualizador verifica o SHA-256 do instalador antes de executá-lo. A versão portátil abre a página de download. A consulta automática pode ser desativada em **Configurações → Sobre**.

Esta compilação não tem assinatura digital nem as chaves privadas de integração do projeto original. O login Nuvio está indisponível. Serviços opcionais como TMDB e Trakt podem precisar de configuração própria.

## Desenvolvimento

Fork independente do [Better Stremio Origin 3.3.15](https://github.com/betterstremio/origin/tree/v3.3.15), sob a [GPL-3.0](LICENSE). O [README original](UPSTREAM.md) descreve o projeto de origem. Os pacotes mantidos aqui são para Windows x64.

Use **Actions → Lumim TV Windows → Run workflow** com as opções padrão para compilar a partir dos fontes. O fluxo executa os testes do atualizador, gera os pacotes e os salva nos artefatos da execução. Para uma nova versão, aumente o número em `VERSION` no formato `X.Y.Z`, compile e publique os arquivos sem renomeá-los em uma release estável com a tag `vX.Y.Z`. O instalador precisa se chamar `io.github.sllinter.lumimtv_X.Y.Z_windows_setup.exe`.
