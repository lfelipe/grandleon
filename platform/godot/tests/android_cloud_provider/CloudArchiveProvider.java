// SPDX-License-Identifier: MIT
package org.grandleon.review.cloud;

import android.database.Cursor;
import android.database.MatrixCursor;
import android.os.CancellationSignal;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract.Document;
import android.provider.DocumentsContract.Root;
import android.provider.DocumentsProvider;
import android.util.Log;
import java.io.FileNotFoundException;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;
import java.util.zip.CRC32;
import javax.net.ssl.HttpsURLConnection;

public final class CloudArchiveProvider extends DocumentsProvider {
    private static final String TAG = "GrandleonCloud";
    private static final String ROOT = "grandleon_cloud";
    private static final String VALID = "Steel and Cedar";
    private static final String MISSING = "Unavailable";
    private static final String RELEASE = "https://raw.githubusercontent.com/lfelipe/grandleon/"
        + "78dc01cec39d847a107c2d61dbb8af7d66dedecf/games/steel_and_cedar/source/";
    private static final String[] ROOT_COLUMNS = {Root.COLUMN_ROOT_ID, Root.COLUMN_DOCUMENT_ID,
        Root.COLUMN_FLAGS, Root.COLUMN_TITLE, Root.COLUMN_MIME_TYPES};
    private static final String[] DOC_COLUMNS = {Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME,
        Document.COLUMN_MIME_TYPE, Document.COLUMN_FLAGS, Document.COLUMN_SIZE};

    @Override public boolean onCreate() { return true; }

    @Override public Cursor queryRoots(String[] projection) {
        MatrixCursor cursor = new MatrixCursor(projection == null ? ROOT_COLUMNS : projection);
        cursor.newRow().add(Root.COLUMN_ROOT_ID, ROOT).add(Root.COLUMN_DOCUMENT_ID, ROOT)
            .add(Root.COLUMN_FLAGS, Root.FLAG_SUPPORTS_IS_CHILD)
            .add(Root.COLUMN_TITLE, "Grandleon Cloud").add(Root.COLUMN_MIME_TYPES, "application/zip");
        return cursor;
    }

    private void addDocument(MatrixCursor cursor, String id) {
        boolean directory = ROOT.equals(id);
        cursor.newRow().add(Document.COLUMN_DOCUMENT_ID, id)
            .add(Document.COLUMN_DISPLAY_NAME, directory ? "Grandleon Cloud" : id + ".grandleon.zip")
            .add(Document.COLUMN_MIME_TYPE, directory ? Document.MIME_TYPE_DIR : "application/zip")
            .add(Document.COLUMN_FLAGS, 0).add(Document.COLUMN_SIZE, null);
    }

    @Override public Cursor queryDocument(String id, String[] projection) throws FileNotFoundException {
        if (!ROOT.equals(id) && !isChildDocument(ROOT, id)) throw new FileNotFoundException(id);
        MatrixCursor cursor = new MatrixCursor(projection == null ? DOC_COLUMNS : projection);
        addDocument(cursor, id);
        return cursor;
    }

    @Override public Cursor queryChildDocuments(String parent, String[] projection, String order)
            throws FileNotFoundException {
        if (!ROOT.equals(parent)) throw new FileNotFoundException(parent);
        MatrixCursor cursor = new MatrixCursor(projection == null ? DOC_COLUMNS : projection);
        addDocument(cursor, VALID);
        addDocument(cursor, MISSING);
        return cursor;
    }

    @Override public boolean isChildDocument(String parent, String id) {
        return ROOT.equals(parent) && (VALID.equals(id) || MISSING.equals(id));
    }

    @Override public ParcelFileDescriptor openDocument(String id, String mode, CancellationSignal cancel)
            throws FileNotFoundException {
        if (!isChildDocument(ROOT, id) || !"r".equals(mode)) throw new FileNotFoundException(id);
        try {
            ParcelFileDescriptor[] pipe = ParcelFileDescriptor.createReliablePipe();
            Log.i(TAG, "Opened " + id + " with descriptor size " + pipe[0].getStatSize());
            new Thread(() -> streamArchive(id, pipe[1], cancel), "grandleon-cloud-document").start();
            return pipe[0];
        } catch (IOException error) {
            throw new FileNotFoundException(error.getMessage());
        }
    }

    private void streamArchive(String id, ParcelFileDescriptor pipe, CancellationSignal cancel) {
        HttpsURLConnection connection = null;
        try {
            String name = VALID.equals(id) ? "project.json" : "unavailable-fixture.json";
            connection = (HttpsURLConnection) new URL(RELEASE + name).openConnection();
            connection.setConnectTimeout(10000);
            connection.setReadTimeout(10000);
            connection.setUseCaches(false);
            connection.setInstanceFollowRedirects(false);
            int status = connection.getResponseCode();
            Log.i(TAG, id + " HTTPS status=" + status);
            if (status != 200) throw new IOException("Source server rejected the document");
            ByteArrayOutputStream downloaded = new ByteArrayOutputStream();
            try (InputStream input = connection.getInputStream()) {
                byte[] data = new byte[4096];
                for (int bytes; (bytes = input.read(data)) >= 0;) {
                    if (cancel != null && cancel.isCanceled()) throw new IOException("Document cancelled");
                    if (downloaded.size() + bytes > 1048576) throw new IOException("Fixture exceeds one MiB");
                    downloaded.write(data, 0, bytes);
                }
            }
            byte[] source = downloaded.toByteArray();
            try (ZipOutputStream zip = new ZipOutputStream(new ParcelFileDescriptor.AutoCloseOutputStream(pipe))) {
                writeStored(zip, "grandleon.json", "{\"format\":\"grandleon-project\",\"version\":1}"
                    .getBytes(StandardCharsets.UTF_8));
                writeStored(zip, "project.json", source);
            }
            byte[] digest = MessageDigest.getInstance("SHA-256").digest(source);
            Log.i(TAG, "Finished " + id + " bytes=" + source.length + " sha256="
                + java.util.HexFormat.of().formatHex(digest));
        } catch (Exception error) {
            Log.i(TAG, "Stream refused " + id + ": " + error.getMessage());
            try { pipe.closeWithError("Unable to read the selected document"); }
            catch (IOException ignored) { }
        } finally {
            if (connection != null) connection.disconnect();
        }
    }

    private void writeStored(ZipOutputStream zip, String name, byte[] bytes) throws IOException {
        ZipEntry entry = new ZipEntry(name);
        CRC32 crc = new CRC32();
        crc.update(bytes);
        entry.setMethod(ZipEntry.STORED);
        entry.setSize(bytes.length);
        entry.setCrc(crc.getValue());
        zip.putNextEntry(entry);
        zip.write(bytes);
        zip.closeEntry();
    }
}
