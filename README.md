# vtlmks.github.io

A small technical blog built with Jekyll for GitHub Pages.

## Local preview

With Ruby and Bundler available, run this command from the repository root.

```sh
./server.sh
```

The script installs missing gems, builds the site, and rebuilds as files change. Open [http://127.0.0.1:4000/](http://127.0.0.1:4000/).

Run `./server.sh --drafts` to preview work in progress.

## Articles

Save published posts as `_posts/YYYY-MM-DD-title.md` with a `title` in the YAML front matter. Put article images in `assets/` and use fenced Markdown blocks for code. The home page shows the latest post. Jekyll updates the archive and RSS feed on each build.

Edit `_config.yml` for site metadata, `about.md` for the About page, and `assets/blog.css` for styling.

When ready to publish, choose **Deploy from a branch** and select `master` and `/(root)` in the repository's GitHub Pages settings.
